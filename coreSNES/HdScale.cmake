# SPDX-License-Identifier: GPL-3.0-or-later
# HD Mode 7 up to 10x. The pinned source keeps room for 9x and reads one digit of the option.
# Changed copies of both folders go first in the search path: every file sees the same PPU.
set(hd_dir "${CMAKE_CURRENT_BINARY_DIR}/hdscale")
include("${CMAKE_CURRENT_LIST_DIR}/../core-common/diagnostics.cmake")
file(COPY "${BSNES_SRC}/sfc/ppu-fast" DESTINATION "${hd_dir}/sfc")
file(COPY "${BSNES_SRC}/target-libretro" DESTINATION "${hd_dir}")

file(READ "${BSNES_SRC}/sfc/ppu-fast/ppu.hpp" source)
emucored_replace_checked(source "Pixel above[256 * 9 * 9];" "Pixel above[256 * 10 * 10];")
emucored_replace_checked(source "Pixel below[256 * 9 * 9];" "Pixel below[256 * 10 * 10];")
file(WRITE "${hd_dir}/sfc/ppu-fast/ppu.hpp" "${source}")

file(READ "${BSNES_SRC}/sfc/ppu-fast/ppu.cpp" source)
emucored_replace_checked(source "new uint16_t[2304 * 2160]()" "new uint16_t[2560 * 2400]()")
file(WRITE "${hd_dir}/sfc/ppu-fast/ppu.cpp" "${source}")
file(READ "${BSNES_SRC}/sfc/ppu-fast/mode7hd.cpp" source)
# Two whole lines (hundreds of kilobytes at a high scale) were copied to read eight numbers.
emucored_replace_checked(source "Line line_a = ppu.lines[y_a];" "const Line& line_a = ppu.lines[y_a];")
emucored_replace_checked(source "Line line_b = ppu.lines[y_b];" "const Line& line_b = ppu.lines[y_b];")
file(WRITE "${hd_dir}/sfc/ppu-fast/mode7hd.cpp" "${source}")

file(READ "${BSNES_SRC}/target-libretro/program.cpp" source)
emucored_replace_checked(source "uint32_t videoOut[2304*2160];" "uint32_t videoOut[2560*2400];")
file(WRITE "${hd_dir}/target-libretro/program.cpp" "${source}")
file(READ "${BSNES_SRC}/target-libretro/libretro.cpp" source)
emucored_replace_checked(source "int val = variable.value[0] - '0';" "int val = atoi(variable.value);")
emucored_replace_checked(source "if (val >= 1 && val <= 8)" "if (val >= 1 && val <= 10)")
emucored_replace_checked(source "info->geometry.max_width   = 2048;  // 8x" "info->geometry.max_width   = 2560;  // 10x")
emucored_replace_checked(source "info->geometry.max_height  = 1920;  // 8x" "info->geometry.max_height  = 2400;  // 10x")
file(WRITE "${hd_dir}/target-libretro/libretro.cpp" "${source}")
target_include_directories(emucored_bsnes_core BEFORE PUBLIC "${hd_dir}/target-libretro" PRIVATE "${hd_dir}")
emucored_use_source(emucored_bsnes_core "${BSNES_SRC}/sfc/ppu-fast/ppu.cpp" "${hd_dir}/sfc/ppu-fast/ppu.cpp")
