// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_rom.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "assembler.h"

using namespace v810;

namespace {
constexpr uint32_t kBase = 0x07000000, kWork = 0x05000000, kVip = 0x0005F800;
constexpr uint32_t kTiles = 0x78000, kMaps = 0x20000, kParameters = 0x35800, kWorlds = 0x3D800, kColumns = 0x3DC00, kSprites = 0x3E000;
constexpr size_t kCode = 0, kData = 0x8000, kMapData = 0x10000, kSize = 0x40000;
// Work memory of the game.
constexpr int32_t kFlag = 0, kFrame = 4, kPad = 8, kSeed = 12, kSortTable = 0x1000, kPoints = 0x2000, kTicks = 0xE08;

void put(std::vector<uint8_t> &rom, size_t at, const std::vector<uint16_t> &code) {
  std::memcpy(rom.data() + at, code.data(), code.size() * 2);
}
uint32_t at(size_t offset) { return kBase + static_cast<uint32_t>(offset); }

/** Tiles: empty, full, chequered, then noise with holes like drawings have. */
void drawTiles(std::vector<uint8_t> &rom, Random &random) {
  for (int tile = 0; tile < 2048; ++tile)
    for (int row = 0; row < 8; ++row) {
      uint16_t bits = 0;
      const int kind = tile % 16;
      for (int x = 0; x < 8; ++x) {
        const int dx = x * 2 - 7, dy = row * 2 - 7;
        int shade = 0;
        if (kind == 1) shade = 1 + tile / 16 % 3;
        else if (kind == 2) shade = (x ^ row) & 1 ? 3 : 1;
        else if (kind < 8) shade = dx * dx + dy * dy < 60 ? 1 + (x + row + tile) % 3 : 0;
        else if (kind != 0) shade = random.below(4);
        bits |= shade << (x * 2);
      }
      std::memcpy(rom.data() + kData + tile * 16 + row * 2, &bits, 2);
    }
  for (size_t i = 0; i < 0x20000; i += 2) {
    const uint32_t r = random.next();
    const uint32_t tile = r % 100 < 45 ? 0 : r >> 8 & 0x7FF;
    const auto cell = static_cast<uint16_t>(tile | (r >> 20 & 3) << 14 | (r >> 22 & 3) << 12);
    std::memcpy(rom.data() + kMapData + i, &cell, 2);
  }
}

enum class Kind { Usual, Still, Quiet, Layers, Pairs };

class Game : Assembler {
public:
  Game(Wait wait, Kind kind) : Assembler(at(kCode)), wait_(wait), kind_(kind), still_(kind == Kind::Still), quiet_(kind == Kind::Quiet) {}

  std::vector<uint16_t> build() {
    set(3, kWork + 0xFF00); // stack
    set(4, kWork);
    set(5, kVip);
    op(LDSR, PSW, 0); // interrupts on
    for (int32_t at : {kFlag, kFrame, kPad}) store(ST_W, 0, at, 4);
    set(6, 0x2545F491);
    store(ST_W, 6, kSeed, 4);
    copy(at(kData), kTiles, 0x8000);
    copy(at(kMapData), kMaps, 0x15800);
    if (still_) {
      set(6, kMaps);
      op(MOV_I, 1, 7); // a full tile, for what is outside of a map
      store(ST_H, 7, 4, 6);
    }
    columnTable();
    picture();
    sound();
    points();

    const Label loop = here();
    waitForFrame();
    readPad();
    load(LD_W, kFrame, 4, 6);
    op(ADD_I, 1, 6);
    store(ST_W, 6, kFrame, 4);
    if (still_) {
      const Label draw = label(), drawn = label();
      imm(ANDI, 31, 6, 6);
      branch(BE, draw);
      jump(JR, drawn);
      bind(draw);
      parameters();
      sprites();
      scene();
      bind(drawn);
      light();
    } else if (quiet_) {
      changes();
    } else if (kind_ == Kind::Layers) {
      layers();
    } else if (kind_ == Kind::Pairs) {
      pairs();
    } else {
      parameters();
      sprites();
      notes();
      sort();
      turn();
      scene();
    }
    jump(JR, loop);
    finish();
    return code;
  }

private:
  const Wait wait_;
  const Kind kind_;
  const bool still_, quiet_;

  // VIP registers from kVip on.
  void vip(int32_t reg, int32_t value) {
    imm(MOVEA, value, 0, 6);
    store(ST_H, 6, reg, 5);
  }
  void copy(uint32_t from, uint32_t to, uint32_t bytes) {
    set(6, from);
    set(7, to);
    set(8, bytes / 4);
    const Label again = here();
    load(LD_W, 0, 6, 9);
    store(ST_W, 9, 0, 7);
    op(ADD_I, 4, 6);
    op(ADD_I, 4, 7);
    op(ADD_I, -1, 8);
    branch(BNE, again);
  }
  void columnTable() {
    set(6, kColumns);
    imm(MOVEA, 0x200, 0, 7);
    imm(MOVEA, 0x00FE, 0, 8);
    const Label again = here();
    store(ST_H, 8, 0, 6);
    op(ADD_I, 2, 6);
    op(ADD_I, -1, 7);
    branch(BNE, again);
  }
  void picture() {
    vip(0x24, 32); // brightness
    vip(0x26, 64);
    vip(0x28, 32);
    vip(0x2A, 0);
    vip(0x2E, 0);
    vip(0x70, 0);
    for (int i = 0; i < 4; ++i) {
      static constexpr int kPalettes[] = {0xE4, 0x90, 0xD8, 0x6C};
      vip(0x60 + i * 2, kPalettes[i]);
      vip(0x68 + i * 2, kPalettes[3 - i]);
      vip(0x48 + i * 2, 255 * (i + 1));
    }
    vip(0x04, 0xE01F);
    vip(0x02, wait_ == Wait::Poll ? 0 : 0x4010); // a new frame, drawing done
    vip(0x22, 0x0302);
    vip(0x42, 0x0002);
  }
  /** Runs what follows, up to bind(end), only in one frame of 128. */
  Label onlyAt(int32_t frame) {
    const Label mine = label(), end = label();
    load(LD_W, kFrame, 4, 7);
    imm(ANDI, 127, 7, 7);
    imm(ADDI, -frame, 7, 7);
    branch(BE, mine);
    jump(JR, end);
    bind(mine);
    return end;
  }
  void leftColumns(int32_t value) {
    set(6, kColumns);
    for (const int32_t eye : {0, 0x200}) {
      imm(MOVEA, 48, 0, 7);
      imm(MOVEA, value, 0, 8);
      const Label again = here();
      store(ST_H, 8, 0x1FE + eye, 6);
      op(ADD_I, -2, 6);
      op(ADD_I, -1, 7);
      branch(BNE, again);
      imm(ADDI, 96, 6, 6);
    }
  }
  void light() {
    // Up in 16 frames, and the same written again after that.
    const Label full = label();
    load(LD_W, kFrame, 4, 7);
    imm(ANDI, 63, 7, 7);
    imm(ADDI, -16, 7, 8);
    branch(BLT, full);
    imm(MOVEA, 16, 0, 7);
    bind(full);
    op(SHL_I, 1, 7);
    store(ST_H, 7, 0x24, 5);
    store(ST_H, 7, 0x28, 5);
    op(SHL_I, 1, 7);
    store(ST_H, 7, 0x26, 5);
    for (const int32_t reg : {0x26, 0x24}) {
      const Label end = onlyAt(reg);
      store(ST_H, 0, reg, 5); // no light for this shade, for a frame
      bind(end);
    }
    Label end = onlyAt(40);
    leftColumns(0x01FE);
    bind(end);
    end = onlyAt(90);
    leftColumns(0x00FE);
    bind(end);
    end = onlyAt(77);
    imm(MOVEA, 12000, 0, 7);
    const Label wait = here();
    op(ADD_I, -1, 7);
    branch(BNE, wait);
    vip(0x42, 0x0001); // stops the drawing, and shows what there is of it
    bind(end);
    // Two pictures are drawn after a change, then none.
    for (const int32_t change : {0, 32, 64, 96, 76}) {
      end = onlyAt(change);
      vip(0x42, 0x0002);
      bind(end);
      if (change == 76) break;
      end = onlyAt(change + 2);
      vip(0x42, 0x0000);
      bind(end);
    }
    for (const int32_t change : {60, 110}) {
      end = onlyAt(change);
      vip(0x70, change == 60); // light where nothing is
      bind(end);
    }
    for (const int32_t frame : {50, 54}) {
      end = onlyAt(frame);
      op(MOV_I, -7, 7);
      for (const int32_t buffer : {0x0000, 0x8000}) {
        set(6, buffer + 100 * 64);
        if (frame == 50) store(ST_W, 7, 16, 6);
        else store(ST_B, 7, 64 + 21, 6);
      }
      bind(end);
    }
  }
  void sound() {
    set(6, 0x01000000);
    // A wave each for the first channels: 32 steps of 6 bits, one every 4 bytes.
    for (int wave = 0; wave < 5; ++wave)
      for (int i = 0; i < 32; ++i) {
        imm(MOVEA, wave == 0 ? (i < 16 ? 63 : 0) : (i * (wave + 2) * 2) & 63, 0, 7);
        store(ST_B, 7, wave * 0x80 + i * 4, 6);
      }
    for (int i = 0; i < 32; ++i) {
      imm(MOVEA, (i * 3 - 48) & 0xFF, 0, 7);
      store(ST_B, 7, 0x280 + i * 4, 6);
    }
    for (int channel = 0; channel < 6; ++channel) {
      const int32_t base = 0x400 + channel * 0x40;
      const int values[] = {0x80, channel % 2 ? 0xA6 : 0x6A, 0x20 + channel * 0x31, 0x4 + channel % 3, 0xF3, channel == 4 ? 0x71 : 0x01, channel % 5};
      for (int i = 0; i < 7; ++i) {
        imm(MOVEA, values[i], 0, 7);
        store(ST_B, 7, base + i * 4, 6);
      }
    }
    imm(MOVEA, 0x3B, 0, 7);
    store(ST_B, 7, 0x51C, 6); // sweep of the fifth channel
  }
  void points() {
    set(6, kWork + kPoints);
    imm(MOVEA, 3 * 128, 0, 7);
    set(8, 1103515245);
    imm(MOVEA, 12345, 0, 9);
    const Label again = here();
    op(MUL, 8, 9);
    imm(ADDI, 12345, 9, 9);
    op(MOV, 9, 10);
    op(SAR_I, 22, 10);
    fpu(CVT_WS, 10, 10);
    store(ST_W, 10, 0, 6);
    op(ADD_I, 4, 6);
    op(ADD_I, -1, 7);
    branch(BNE, again);
  }
  void waitForFrame() {
    if (wait_ == Wait::Poll) {
      // Until drawing has ended and the next picture has begun.
      const Label drawing = here();
      load(LD_H, 0x40, 5, 6);
      imm(ANDI, 0x0C, 6, 6);
      branch(BNE, drawing);
      const Label idle = here();
      load(LD_H, 0x40, 5, 6);
      imm(ANDI, 0x0C, 6, 6);
      branch(BE, idle);
      return;
    }
    const Label again = here();
    if (wait_ == Wait::Halt) op(HALT, 0);
    load(LD_W, kFlag, 4, 6);
    op(CMP_I, 0, 6);
    branch(BE, again);
    store(ST_W, 0, kFlag, 4);
  }
  void readPad() {
    set(10, 0x02000000);
    imm(MOVEA, 0x84, 0, 6);
    store(ST_B, 6, 0x28, 10);
    const Label busy = here();
    load(LD_B, 0x28, 10, 6);
    imm(ANDI, 2, 6, 6);
    branch(BNE, busy);
    load(LD_B, 0x14, 10, 7);
    load(LD_B, 0x10, 10, 8);
    imm(ANDI, 0xFF, 8, 8);
    op(SHL_I, 8, 7);
    op(OR, 8, 7);
    store(ST_H, 7, kPad, 4);
  }
  /** Tables of the layers that are bent by lines or turned: written anew for every frame. */
  void parameters() {
    set(7, kParameters);
    imm(MOVEA, 224, 0, 8);
    load(LD_W, kFrame, 4, 9);
    const Label again = here();
    op(MOV, 9, 10);
    imm(ANDI, 31, 10, 10);
    imm(ADDI, -16, 10, 10);
    store(ST_H, 10, 0, 7);
    op(NOT, 10, 11);
    store(ST_H, 11, 2, 7);
    // turned: where a line starts, and the step along it (1/8 and 1/512 pixels)
    op(MOV, 9, 11);
    op(SHL_I, 3, 11);
    store(ST_H, 11, 0x1000, 7);
    op(MOV_I, 3, 12);
    store(ST_H, 12, 0x1002, 7);
    op(MOV, 8, 12);
    op(SHL_I, 3, 12);
    store(ST_H, 12, 0x1004, 7);
    imm(ANDI, 255, 9, 13);
    imm(ADDI, 384, 13, 13);
    store(ST_H, 13, 0x1006, 7);
    imm(ANDI, 63, 9, 13);
    store(ST_H, 13, 0x1008, 7);
    imm(ADDI, 16, 7, 7);
    op(ADD_I, 1, 9);
    op(ADD_I, -1, 8);
    branch(BNE, again);
  }
  void sprites() {
    set(7, kSprites);
    imm(MOVEA, 512, 0, 8);
    load(LD_W, kFrame, 4, 9);
    set(12, 0x4D2F);
    const Label again = here();
    op(MOV, 8, 10);
    op(MUL, 12, 10);
    op(ADD, 9, 10);
    imm(ANDI, 511, 10, 11);
    imm(ADDI, -64, 11, 11);
    store(ST_H, 11, 0, 7);
    imm(ANDI, 15, 8, 11);
    imm(ORI, 0xC000, 11, 11);
    store(ST_H, 11, 2, 7);
    op(SHR_I, 9, 10);
    imm(ANDI, 255, 10, 11);
    store(ST_H, 11, 4, 7);
    op(SHR_I, 3, 10);
    store(ST_H, 10, 6, 7);
    op(ADD_I, 8, 7);
    op(ADD_I, -1, 8);
    branch(BNE, again);
  }
  void notes() {
    set(6, 0x01000000);
    load(LD_W, kFrame, 4, 7);
    for (int channel = 0; channel < 6; ++channel) {
      op(MOV, 7, 8);
      op(SHR_I, 2 + channel % 3, 8);
      imm(ANDI, 7, 8, 8);
      imm(ADDI, 1 + channel, 8, 8);
      op(SHL_I, 5, 8);
      store(ST_B, 8, 0x408 + channel * 0x40, 6);
    }
    const Label quiet = label();
    imm(ANDI, 15, 7, 8);
    branch(BNE, quiet);
    imm(MOVEA, 0x80, 0, 8);
    for (int channel = 0; channel < 6; ++channel) store(ST_B, 8, 0x400 + channel * 0x40, 6);
    bind(quiet);
  }
  /** What a game's logic is like: compares, branches, calls, tables. */
  void sort() {
    const Label swap = label(), past = label();
    load(LD_W, kSeed, 4, 9);
    set(6, kWork + kSortTable);
    imm(MOVEA, 48, 0, 7);
    const Label fill = here();
    op(MOV, 9, 10);
    op(SHL_I, 13, 10);
    op(XOR, 10, 9);
    op(MOV, 9, 10);
    op(SHR_I, 17, 10);
    op(XOR, 10, 9);
    op(MOV, 9, 10);
    op(SHL_I, 5, 10);
    op(XOR, 10, 9);
    store(ST_W, 9, 0, 6);
    op(ADD_I, 4, 6);
    op(ADD_I, -1, 7);
    branch(BNE, fill);
    store(ST_W, 9, kSeed, 4);
    imm(MOVEA, 47, 0, 7);
    const Label outer = here();
    set(6, kWork + kSortTable);
    op(MOV, 7, 8);
    const Label inner = here(), ordered = label();
    load(LD_W, 0, 6, 10);
    load(LD_W, 4, 6, 11);
    op(CMP, 11, 10);
    branch(BLE, ordered);
    jump(JAL, swap);
    bind(ordered);
    op(ADD_I, 4, 6);
    op(ADD_I, -1, 8);
    branch(BNE, inner);
    op(ADD_I, -1, 7);
    branch(BNE, outer);
    branch(BR, past);
    bind(swap);
    store(ST_W, 11, 0, 6);
    store(ST_W, 10, 4, 6);
    op(JMP, 31);
    bind(past);
  }
  /** Turns the points with floating point, the way the console's few 3D games do. */
  void turn() {
    set(6, kWork + kPoints);
    imm(MOVEA, 128, 0, 7);
    set(20, 0x3F7F62B6); // 0.9976
    set(21, 0x3D8DE8CA); // 0.0693
    set(22, 0x43000000); // 128
    const Label again = here();
    load(LD_W, 0, 6, 10);
    load(LD_W, 4, 6, 11);
    load(LD_W, 8, 6, 12);
    op(MOV, 10, 13);
    op(MOV, 11, 14);
    fpu(MULF_S, 20, 10);
    fpu(MULF_S, 21, 14);
    fpu(SUBF_S, 14, 10);
    fpu(MULF_S, 21, 13);
    fpu(MULF_S, 20, 11);
    fpu(ADDF_S, 13, 11);
    store(ST_W, 10, 0, 6);
    store(ST_W, 11, 4, 6);
    fpu(TRNC_SW, 12, 15);
    op(SAR_I, 3, 15);
    imm(ADDI, 256, 15, 15);
    fpu(CVT_WS, 15, 16);
    fpu(MULF_S, 22, 10);
    fpu(DIVF_S, 16, 10);
    fpu(CVT_SW, 10, 10);
    store(ST_W, 10, 0x800, 6);
    op(MOV_I, 3, 17);
    op(DIV, 17, 15);
    op(MULU, 17, 15);
    imm(ADDI, 12, 6, 6);
    op(ADD_I, -1, 7);
    branch(BNE, again);
  }
  /** Fills in the layers, a different set for each scene. */
  void toggled(int32_t reg, uint32_t base, int32_t value, int32_t other, Op op = ST_H) {
    imm(MOVEA, value, 0, 6);
    const Label even = label();
    load(LD_W, kFrame, 4, 7);
    imm(ANDI, 128, 7, 7);
    branch(BE, even);
    imm(MOVEA, other, 0, 6);
    bind(even);
    set(7, base);
    store(op, 6, reg, 7);
  }
  /** Interrupts of the timer all the time, more or less often; how many there were is seen in a palette. Then its counter is
   *  watched on its way down. */
  void timer() {
    constexpr uint32_t kChips = 0x02000000;
    Label end = onlyAt(3);
    toggled(0x18, kChips, 37, 90, ST_B);
    imm(MOVEA, 0, 0, 6);
    store(ST_B, 6, 0x1C, 7);
    imm(MOVEA, 0x1D, 0, 6);
    store(ST_B, 6, 0x20, 7);
    bind(end);
    end = onlyAt(70);
    set(8, kChips);
    const Label far = here(); // far from the next interrupt
    load(LD_B, 0x18, 8, 6);
    imm(ADDI, -30, 6, 6);
    branch(BNE, far);
    imm(MOVEA, 11, 0, 6);
    store(ST_B, 6, 0x18, 8); // while it runs: the next one comes earlier at once
    imm(MOVEA, 2000, 0, 6);
    const Label wait = here();
    op(ADD_I, -1, 6);
    branch(BNE, wait);
    load(LD_W, kTicks, 4, 6);
    op(SHL_I, 2, 6);
    store(ST_H, 6, 0x64, 5);
    set(6, kColumns);
    imm(MOVEA, 0x01FE, 0, 7);
    store(ST_H, 7, 0x340, 6); // the last columns of the right eye, twice as long
    bind(end);
    for (const int32_t frame : {30, 60, 90, 120}) {
      end = onlyAt(frame);
      load(LD_W, kTicks, 4, 6);
      op(SHL_I, 2, 6);
      store(ST_H, 6, 0x66, 5);
      set(7, kChips);
      const Label more = here();
      load(LD_B, 0x18, 7, 6);
      op(CMP_I, 5, 6);
      branch(BNE, more);
      const Label again = here(); // to the next value, in a loop of nothing else
      load(LD_B, 0x18, 7, 8);
      op(CMP, 8, 6);
      branch(BE, again);
      op(SHL_I, 2, 8);
      store(ST_H, 8, 0x6E, 5);
      bind(end);
    }
  }
  /** The drawing goes on all the time. Every few frames one thing it is made from changes, to and fro. */
  void changes() {
    timer();
    int32_t frame = 1;
    const auto step = [&](auto &&what) {
      const Label end = onlyAt(frame);
      what();
      bind(end);
      frame += 7;
    };
    const auto everything = [&] {
      parameters();
      sprites();
      scene();
    };
    step(everything);
    for (const int32_t reg : {0x60, 0x62, 0x64, 0x66}) step([&] { toggled(reg, kVip, 0x1C, 0xB4); });
    step([&] { for (const int32_t reg : {0x68, 0x6A, 0x6C, 0x6E}) toggled(reg, kVip, 0x1C, 0xB4); });
    step([&] { toggled(0x4E, kVip, 300, 1023); });
    step([&] { toggled(0x70, kVip, 2, 0); });
    step([&] { for (int32_t row = 0; row < 16; row += 2) toggled(5 * 16 + row, kTiles, 0x1234, 0x7FFF); });
    step([&] { for (int32_t tile = 0; tile < 64; ++tile) toggled(tile * 16 + 5, kTiles, 0x55, 0x3C, ST_B); });
    step([&] { for (int32_t cell = 0; cell < 32; ++cell) toggled(0x4A0 + cell * 2, kMaps, 0x4015, 0x0026); });
    step([&] { for (int32_t cell = 0; cell < 32; ++cell) toggled(0x5A0 + cell * 2, kMaps, 0x31, 0x42, ST_B); });
    step([&] { toggled(31 * 32 + 2, kWorlds, 40, -9); });
    // Over a finished picture, in both buffers.
    step([&] { for (const uint32_t buffer : {0x0000u, 0x18000u}) for (int32_t x = 0; x < 24; ++x) toggled(x * 64 + 6, buffer + 90 * 64, 0x1B1B, 0x2222); });
    step([&] { for (const uint32_t buffer : {0x8000u, 0x10000u}) for (int32_t x = 0; x < 24; ++x) toggled(x * 64 + 31, buffer + 90 * 64, 0x1B, 0x22, ST_B); });
    // A drawing with nothing new in it is stopped halfway.
    step([&] {
      imm(MOVEA, 12000, 0, 7);
      const Label wait = here();
      op(ADD_I, -1, 7);
      branch(BNE, wait);
      vip(0x42, 0x0001);
      vip(0x42, 0x0002);
    });
    step(everything);
  }
  template <typename What> void once(int32_t frame, What &&what) {
    const Label mine = label(), end = label();
    load(LD_W, kFrame, 4, 7);
    imm(ADDI, -frame, 7, 7);
    branch(BE, mine);
    jump(JR, end);
    bind(mine);
    what();
    bind(end);
  }
  /** Rows of one cell and of another one, in turn. */
  void fillMap(uint32_t map, uint32_t even, uint32_t odd) {
    set(6, kMaps + map * 0x2000);
    imm(MOVEA, 64, 0, 7);
    set(8, even * 0x10001);
    set(9, odd * 0x10001);
    const Label again = here();
    for (int32_t at = 0; at < 128; at += 4) store(ST_W, 8, at, 6);
    op(MOV, 8, 10);
    op(MOV, 9, 8);
    op(MOV, 10, 9);
    imm(ADDI, 128, 6, 6);
    op(ADD_I, -1, 7);
    branch(BNE, again);
  }
  void world(int number, uint32_t head, int x = 0, int parallax = 0, int y = 0, int right = 383, int bottom = 223) {
    set(7, kWorlds + number * 32);
    int32_t to = 0;
    for (const int value : {static_cast<int>(head), x, parallax, y, 0, 0, 0, right, bottom, 0, 0}) {
      imm(MOVEA, static_cast<int16_t>(value), 0, 8);
      store(ST_H, 8, to, 7);
      to += 2;
    }
  }
  /** For the colours by layer. Every tile is of one shade, and the first one is switched off. */
  void layers() {
    once(1, [&] {
      vip(0x24, 0);
      vip(0x26, 16);
      vip(0x28, 16);
      vip(0x62, 0xE4); // the second palette is like the first
      fillMap(0, 1, 1);
      fillMap(1, 17, 17);
      fillMap(2, 33, 81);
      fillMap(3, 17, 17);
      world(31, 0xC000); // there, but nobody sees it
      world(30, 0xC001, 0, 0, 160, 383, 63);
      world(29, 0xC002, 300, 0, 10, 59, 135); // a little too high for a figure
      world(28, 0xC003, 40, 0, 10, 99, 59);   // a figure
      world(27, 0x40);
    });
    // Another palette for the figure when half of the picture is drawn: one picture is made of both, the next is not, and
    // the shades are the same in all of them.
    once(100, [&] {
      imm(MOVEA, 12000, 0, 7);
      const Label wait = here();
      op(ADD_I, -1, 7);
      branch(BNE, wait);
      fillMap(3, 0x4011, 0x4011);
    });
    once(180, [&] { leftColumns(0x01FE); }); // more light than ever on the left, and nothing else
    once(210, [&] { // more everywhere
      vip(0x26, 24);
      vip(0x28, 24);
    });
    once(240, [&] { vip(0x24, 8); });
  }
  /** For colour packs: a layer for each eye. Which part of one is which of the other is estimated now and then. */
  void pairs() {
    once(1, [&] {
      fillMap(1, 33, 33);
      world(31, 0x8007, 0, 3);
      world(30, 0x4008, 0, 3);
      world(29, 0x40);
    });
    once(10, [&] { copy(at(kMapData) + 9 * 0x2000, kMaps + 8 * 0x2000, 0x2000); }); // the layer stays where it is
    once(110, [&] { world(30, 0x4008, 5, 3); });
    const auto drawn = [&] { // what follows is for the next picture as a whole
      set(6, 50000);
      const Label wait = here();
      op(ADD_I, -1, 6);
      branch(BNE, wait);
    };
    // Hidden behind another one, and moved when it is seen again: that asks for a new estimate, for it was seen lately.
    once(140, [&] {
      drawn();
      world(28, 0x40);
      world(29, 0xC001);
    });
    once(180, [&] {
      drawn();
      world(30, 0x4008, 9, 3);
      world(29, 0x40);
    });
  }
  void scene() {
    struct World { uint32_t head; int gx, gp, gy, mx, mp, my, w, h; uint32_t table; bool scroll; };
    static constexpr uint32_t kBoth = 0xC000, kLeft = 0x8000, kRight = 0x4000, kBent = 0x1000, kTurned = 0x2000, kObjects = 0x3000;
    std::vector<std::vector<World>> scenes = {
        {{kBoth | 0, 0, 0, 0, 0, 8, 0, 383, 223, 0, true}, {kBoth | 1, 0, 0, 0, 40, 4, 16, 383, 223, 0, true}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}, {kBoth | 2, 32, -4, 160, 0, 0, 0, 255, 40, 0, false}},
        {{kBoth | kBent | 3, 0, 0, 0, 0, 6, 0, 383, 223, kParameters, true}, {kBoth | 4, 8, 2, 8, 0, 0, 0, 120, 100, 0, true}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}},
        {{kBoth | kTurned | 5, 0, 0, 0, 0, 0, 0, 383, 223, kParameters + 0x1000, false}, {kBoth | 6, 60, 5, 60, 0, 0, 0, 200, 90, 0, true}},
        {{kLeft | 7, 0, 3, 0, 0, 0, 0, 383, 223, 0, true}, {kRight | 8, 0, 3, 0, 0, 0, 0, 383, 223, 0, true}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}},
        {{kBoth | 0x0500 | 0, 0, 0, 0, 0, 10, 0, 383, 223, 0, true}, {kBoth | 1, 0, 0, 0, 0, 7, 0, 383, 223, 0, true}, {kBoth | 2, 0, 0, 0, 0, 4, 0, 383, 223, 0, true}, {kBoth | 3, 0, 0, 0, 0, 1, 0, 383, 223, 0, true}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}, {kBoth | 4, 0, -2, 0, 0, 0, 0, 383, 30, 0, false}},
        {}, // drawn by the processor
        {{kBoth | 0x0080 | 9, -20, 0, -10, -100, 0, -60, 420, 260, 0, true}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}, {kBoth | kObjects, 0, 0, 0, 0, 0, 0, 0, 0, 0, false}},
        {{kBoth | 1, 100, 9, 60, 0, 0, 0, 180, 100, 0, true}},
    };
    if (still_) {
      // For the colours by layer, which take small layers for figures: a high one of a single tile, and one that gets
      // smaller, which they believe only after a while.
      const World none{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, false};
      scenes[0].push_back({kBoth | 0x0080 | 4, 300, 2, 10, 600, 0, 600, 60, 199, 0, false});
      scenes[0].push_back({kBoth | 5, 20, 0, 60, 0, 0, 0, 170, 60, 0, false});
      scenes[1].insert(scenes[1].end(), {none, none, {kBoth | 5, 200, 0, 60, 0, 0, 0, 60, 60, 0, false}});
    }
    const Label done = label();
    load(LD_W, kFrame, 4, 6);
    op(MOV, 6, 9);
    op(SHR_I, 6, 6);
    imm(ANDI, 7, 6, 6);
    set(7, kWorlds + 31 * 32);
    for (size_t s = 0; s < scenes.size(); ++s) {
      const Label next = label(), mine = label();
      op(CMP_I, static_cast<uint32_t>(s), 6);
      branch(BE, mine);
      jump(JR, next);
      bind(mine);
      int32_t to = 0;
      for (const World &w : scenes[s]) {
        const uint32_t values[] = {w.head, uint32_t(w.gx), uint32_t(w.gp), uint32_t(w.gy), uint32_t(w.mx), uint32_t(w.mp), uint32_t(w.my), uint32_t(w.w), uint32_t(w.h), (w.table - kMaps) / 2 & 0xFFFF, uint32_t(w.table ? 0 : 2)};
        for (size_t i = 0; i < std::size(values); ++i) {
          imm(MOVEA, static_cast<int16_t>(values[i]), 0, 8);
          if (w.scroll && (i == 4 || i == 6)) op(ADD, 9, 8);
          store(ST_H, 8, to + static_cast<int32_t>(i) * 2, 7);
        }
        to -= 32;
      }
      imm(MOVEA, 0x40, 0, 8); // the last one
      store(ST_H, 8, to, 7);
      if (scenes[s].empty()) lines();
      jump(JR, done);
      bind(next);
    }
    bind(done);
  }
  /** Slanting lines, straight into the picture that is not on the screen, and a block moved with bit strings. */
  void lines() {
    set(10, 0x00000000);
    load(LD_H, 0x40, 5, 11);
    imm(ANDI, 0x08, 11, 11);
    const Label first = label();
    branch(BE, first);
    set(10, 0x00008000);
    bind(first);
    for (const uint32_t eye : {0u, 0x10000u}) {
      set(12, eye);
      op(ADD, 10, 12);
      imm(MOVEA, 384, 0, 13);
      op(MOV, 9, 14);
      const Label column = here();
      imm(ANDI, 47, 14, 15);
      op(ADD, 12, 15);
      op(MOV_I, eye ? 7 : 13, 16);
      store(ST_B, 16, 0, 15);
      op(NOT, 16, 16);
      store(ST_B, 16, 5, 15);
      imm(ADDI, 64, 12, 12);
      op(ADD_I, eye ? 3 : 2, 14);
      op(ADD_I, -1, 13);
      branch(BNE, column);
      op(MOV_I, 5, 26);
      op(MOV_I, 3, 27);
      imm(MOVEA, 2000, 0, 28);
      set(29, eye + 0x2000);
      op(ADD, 10, 29);
      set(30, at(kData) + 0x400);
      op(BSTR, MOVBSU);
    }
  }
};
} // namespace

static std::vector<uint8_t> gameRom(Wait wait, Kind kind) {
  std::vector<uint8_t> rom(kSize, 0xFF);
  Random random(77);
  drawTiles(rom, random);
  put(rom, kCode, Game(wait, kind).build());

  // Every vector: back to where it came from. A game of ours raises no exceptions.
  for (size_t vector = 0xFE00; vector < 0x10000; vector += 16) {
    Assembler back(at(kSize - 0x10000 + vector));
    back.op(RETI, 0);
    put(rom, kSize - 0x10000 + vector, back.code);
  }
  // The video chip's interrupt: say so in the work memory.
  Assembler interrupt(0xFFFFFE40);
  interrupt.store(ST_W, 30, 0xE00, 4);
  const auto more = interrupt.label();
  interrupt.branch(BR, more);
  while (interrupt.address() < 0xFFFFFE50) interrupt.nop();
  interrupt.op(RETI, 0); // (level 5: never)
  while (interrupt.address() < 0xFFFFFE80) interrupt.nop();
  interrupt.bind(more);
  interrupt.store(ST_W, 29, 0xE04, 4);
  interrupt.load(LD_H, 0, 5, 30);
  interrupt.store(ST_H, 30, 4, 5);
  interrupt.imm(ANDI, 0x10, 30, 29);
  const auto other = interrupt.label();
  interrupt.branch(BE, other);
  interrupt.store(ST_W, 30, kFlag, 4);
  interrupt.bind(other);
  interrupt.load(LD_W, 0xE00, 4, 30);
  interrupt.load(LD_W, 0xE04, 4, 29);
  interrupt.op(RETI, 0);
  interrupt.finish();
  put(rom, kSize - 0x200 + 0x40, interrupt.code);
  // The timer's: it is started again, and counted.
  Assembler timer(0xFFFFFE10);
  timer.store(ST_W, 30, kTicks + 4, 4);
  const auto rest = timer.label();
  timer.jump(JR, rest);
  while (timer.address() < 0xFFFFFEC0) timer.nop();
  timer.bind(rest);
  timer.store(ST_W, 29, kTicks + 8, 4);
  timer.imm(MOVHI, 0x0200, 0, 30);
  timer.imm(MOVEA, 0x1D, 0, 29);
  timer.store(ST_B, 29, 0x20, 30);
  timer.load(LD_W, kTicks, 4, 29);
  timer.op(ADD_I, 1, 29);
  timer.store(ST_W, 29, kTicks, 4);
  timer.load(LD_W, kTicks + 4, 4, 30);
  timer.load(LD_W, kTicks + 8, 4, 29);
  timer.op(RETI, 0);
  timer.finish();
  std::memcpy(&rom[kSize - 0x200 + 0x10], timer.code.data(), 8);
  std::memcpy(&rom[kSize - 0x200 + 0xC0], timer.code.data() + 0xB0 / 2, timer.code.size() * 2 - 0xB0);
  Assembler reset(0xFFFFFFF0);
  reset.set(1, at(kCode));
  reset.op(JMP, 1);
  put(rom, kSize - 16, reset.code);
  static constexpr char kTitle[] = "ECD TEST GAME       \0\0\0\0\0EDEVB\0";
  std::memcpy(rom.data() + kSize - 0x220, kTitle, 32);
  return rom;
}

std::vector<uint8_t> testRom(Wait wait) { return gameRom(wait, Kind::Usual); }
std::vector<uint8_t> stillRom() { return gameRom(Wait::Flag, Kind::Still); }
std::vector<uint8_t> quietRom() { return gameRom(Wait::Flag, Kind::Quiet); }
std::vector<uint8_t> layersRom() { return gameRom(Wait::Flag, Kind::Layers); }
std::vector<uint8_t> pairsRom() { return gameRom(Wait::Flag, Kind::Pairs); }

std::vector<uint8_t> noiseRom(uint32_t seed) {
  constexpr size_t size = 1 << 17;
  std::vector<uint8_t> rom(size);
  Random random(seed);
  Assembler a(kBase);
  static constexpr Op kPlain[] = {MOV, ADD, SUB, CMP, SHL, SHR, SAR, MUL, DIV, MULU, DIVU, OR, AND, XOR, NOT, MOV_I, ADD_I, SETF, CMP_I, SHL_I, SHR_I, SAR_I};
  static constexpr Op kImmediate[] = {MOVEA, ADDI, ORI, ANDI, XORI, MOVHI};
  static constexpr Op kLoads[] = {LD_B, LD_H, LD_W, IN_B, IN_H, IN_W};
  static constexpr Op kStores[] = {ST_B, ST_H, ST_W, OUT_B, OUT_H, OUT_W};
  static constexpr uint32_t kPlaces[] = {0x00000000, 0x00010000, 0x00020000, 0x0003D800, 0x0003E000, 0x00078000, 0x0005F800, 0x01000000, 0x01000400, 0x02000000, 0x05000000, 0x06000000, 0x07000000};
  // The screen on, at every round: random writes switch it off now and then.
  a.set(8, kVip);
  static constexpr struct { int reg, value; } kScreen[] = {{0x24, 40}, {0x26, 80}, {0x28, 60}, {0x60, 0xE4}, {0x68, 0xD8}, {0x22, 0x0302}, {0x42, 0x0002}};
  for (const auto &s : kScreen) {
    a.imm(MOVEA, s.value, 0, 9);
    a.store(ST_H, 9, s.reg, 8);
  }
  while (a.code.size() < (size - 0x1000) / 2) {
    const uint32_t kind = random.below(100), q = random.below(32);
    uint32_t r = 1 + random.below(30);
    if (r >= 8 && r < 16) r += 8; // the pointers stay
    if (a.code.size() % 64 < 4) {
      uint32_t place = random.below(std::size(kPlaces));
      if (kPlaces[place] == kVip && random.chance(80)) place = 0;
      a.set(8 + random.below(8), kPlaces[place] + random.below(0x800) * 2);
    }
    else if (kind < 45) a.op(kPlain[random.below(std::size(kPlain))], q, r);
    else if (kind < 60) a.imm(kImmediate[random.below(std::size(kImmediate))], static_cast<int16_t>(random.next()), q, r);
    else if (kind < 73) a.load(kLoads[random.below(std::size(kLoads))], random.below(512) * 2, 8 + random.below(8), r);
    else if (kind < 88) a.store(kStores[random.below(std::size(kStores))], q, random.below(512) * 2, 8 + random.below(8));
    else if (kind < 92) a.half(0x8000 | random.below(16) << 9 | (4 + random.below(60) * 2)); // onwards
    else if (kind < 99) a.fpu(static_cast<Fpu>(random.below(13)), q, r);
    else a.op(static_cast<Op>(0x1B), 0, 0); // no such instruction
  }
  while (a.code.size() < (size - 0x800) / 2) a.nop(); // whatever jumps over the end lands here
  const auto back = a.label();
  a.bind(back);
  a.imm(MOVHI, 0x700, 0, 1);
  a.op(JMP, 1);
  put(rom, 0, a.code);
  for (size_t vector = size - 0x200; vector < size; vector += 16) {
    Assembler back(0);
    if (vector >= size - 0x100) { // an exception: past the instruction that raised it
      back.op(STSR, EIPC, 1);
      back.op(ADD_I, 2, 1);
      back.op(LDSR, EIPC, 1);
    }
    back.op(RETI, 0);
    put(rom, vector, back.code);
  }
  Assembler reset(0);
  reset.op(LDSR, PSW, 0);
  reset.imm(MOVHI, 0x700, 0, 1);
  reset.op(JMP, 1);
  put(rom, size - 16, reset.code);
  return rom;
}

std::vector<uint8_t> romByName(const std::string &name) {
  if (name == "poll") return testRom(Wait::Poll);
  if (name == "flag") return testRom(Wait::Flag);
  if (name == "halt") return testRom(Wait::Halt);
  if (name == "still") return stillRom();
  if (name == "quiet") return quietRom();
  if (name == "layers") return layersRom();
  if (name == "pairs") return pairsRom();
  if (name.rfind("noise", 0) == 0) return noiseRom(static_cast<uint32_t>(std::atoi(name.c_str() + 5)));
  std::ifstream file(name, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}
