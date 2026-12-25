# SPDX-License-Identifier: GPL-3.0-or-later
# Profile guided optimization of a core's own code, included right after project().
#   ECD_PGO=generate          an instrumented library that writes files/pgo/<core>-<pid>.profraw while games run
#   ECD_PGO=<path>.profdata   optimizes with the merged profile
#   ECD_PGO=                  neither
# Record: gradlew :app:assembleRelease -PecdPgo=generate, play, pull the .profraw files,
#   llvm-profdata merge -o core/<core>/pgo/<core>.profdata *.profraw
set(ECD_PGO "" CACHE STRING "PGO: empty (off), generate, or the path of a merged .profdata")

# The writer goes into the core's library, only in an instrumented build.
function(ecd_profile_writer target name)
    if(ECD_PGO STREQUAL "generate")
        target_sources(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/profile_writer.cpp")
        target_compile_definitions(${target} PRIVATE ECD_PGO_NAME="${name}")
    endif()
endfunction()

if(ECD_PGO)
    # Static functions are named after their file, relative to this folder: the profile fits any checkout.
    string(REGEX MATCHALL "/" slashes "${CMAKE_SOURCE_DIR}/")
    list(LENGTH slashes depth)
    add_compile_options("SHELL:-mllvm -static-func-strip-dirname-prefix=${depth}")
endif()
if(ECD_PGO STREQUAL "generate")
    add_compile_options(-fprofile-generate)
    add_link_options(-fprofile-generate)
    message(STATUS "PGO: instrumented build")
elseif(ECD_PGO)
    if(NOT EXISTS "${ECD_PGO}")
        message(FATAL_ERROR "PGO profile not found: ${ECD_PGO}")
    endif()
    # A new profile has to rebuild every file: objects of two profiles do not link together.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ECD_PGO}")
    file(MD5 "${ECD_PGO}" ECD_PGO_HASH)
    add_compile_definitions(ECD_PGO_PROFILE=0x${ECD_PGO_HASH})
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:-fprofile-use=${ECD_PGO}>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wno-profile-instr-unprofiled>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wno-profile-instr-out-of-date>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-Wno-profile-instr-missing>")
    message(STATUS "PGO: optimized with ${ECD_PGO}")
endif()
