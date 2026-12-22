# SPDX-License-Identifier: GPL-3.0-or-later
# Changed copies of upstream sources in the build folder; the submodule itself stays as pinned.
include("${CMAKE_CURRENT_LIST_DIR}/../core-common/diagnostics.cmake")

function(emucored_n64_run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result ERROR_VARIABLE message)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot prepare the N64 sources: ${message}")
    endif()
endfunction()

function(emucored_n64_sources upstream output)
    if(EXISTS "${output}/.ready")
        return()
    endif()
    file(REMOVE_RECURSE "${output}")
    file(MAKE_DIRECTORY "${output}")

    # From Git rather than from the checkout, which has CRLF line endings on Windows.
    emucored_n64_run(git -C "${upstream}" -c core.autocrlf=false archive
        --format=tar -o "${output}/gliden64.tar" HEAD GLideN64/src)
    emucored_n64_run("${CMAKE_COMMAND}" -E chdir "${output}" "${CMAKE_COMMAND}" -E tar xf gliden64.tar)
    file(REMOVE "${output}/gliden64.tar")
    get_filename_component(parent "${output}" DIRECTORY)
    foreach(patch gliden64-upstream gliden64-emucored)
        # The folder lies inside our own repository, where Git would skip the files without a word.
        emucored_n64_run("${CMAKE_COMMAND}" -E chdir "${output}" "${CMAKE_COMMAND}" -E env
            "GIT_CEILING_DIRECTORIES=${parent}" git apply --whitespace=nowarn
            "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/patches/${patch}.patch")
    endforeach()
    file(READ "${output}/GLideN64/src/Graphics/OpenGLContext/GLSL/glsl_ShaderStorage.cpp" source)
    if(NOT source MATCHES "replaceStorageFile")
        message(FATAL_ERROR "The GLideN64 patches were not applied")
    endif()

    # The core turned every sound into 44100 Hz and we turned that into the 48000 Hz of the device.
    file(READ "${upstream}/custom/mupen64plus-core/plugin/audio_libretro/audio_backend_libretro.c" source)
    emucored_replace_checked(source "ratio             = 44100.0 / GameFreq;" "ratio             = 48000.0 / GameFreq;")
    emucored_replace_checked(source "(GameFreq > 44100) ?" "(GameFreq > 48000) ?")
    file(WRITE "${output}/audio_backend_libretro.c" "${source}")
    file(READ "${upstream}/libretro/libretro.c" source)
    emucored_replace_checked(source "info->timing.sample_rate = 44100.0;" "info->timing.sample_rate = 48000.0;")
    file(WRITE "${output}/libretro.c" "${source}")
    file(TOUCH "${output}/.ready")
endfunction()
