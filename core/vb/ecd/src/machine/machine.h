// SPDX-License-Identifier: GPL-3.0-or-later
// The console as one object for the bridge and the tests. The engine keeps its state in globals, so there is one.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "../video/shown.h"

namespace vb
{
   class Cpu;
   struct CpuBus;
   constexpr int kEyeWidth = 384, kWidth = 2 * kEyeWidth, kHeight = 224;
   constexpr int kSampleRate = 44100;
   constexpr double kFrameRate = 50.27;
   constexpr size_t kSaveRamSize = 65536, kWorkRamSize = 65536;
   constexpr size_t kMinRom = 256, kMaxRom = 16u << 20;

   enum Button : uint16_t
   {
      kA = 1 << 0, kB = 1 << 1, kR = 1 << 2, kL = 1 << 3,
      kRightUp = 1 << 4, kRightRight = 1 << 5, kLeftRight = 1 << 6, kLeftLeft = 1 << 7,
      kLeftDown = 1 << 8, kLeftUp = 1 << 9, kStart = 1 << 10, kSelect = 1 << 11,
      kRightLeft = 1 << 12, kRightDown = 1 << 13
   };

   // What waits in the sound buffers and is not part of a save state: kept aside while run-ahead looks into the future.
   struct SoundTail
   {
      std::vector<uint8_t> bytes;
   };

   // rom: a power of two of bytes, kMinRom to kMaxRom.
   bool load(const uint8_t *rom, size_t size);
   void unload();
   void reset();
   // For the tests: what makes the processor of the next game. As it is, the recompiler, or the interpreter where the
   // system allows no code to be made.
   using MakeProcessor = std::unique_ptr<Cpu> (*)(const CpuBus &);
   void setProcessor(MakeProcessor make);
   const char *processorName();

   // picture: kWidth x kHeight pixels (B, G, R, tag: see vip.c), the left eye first; null: nobody looks at this frame.
   // sound: left and right in turn, room for maxFrames of them. Returns how many came.
   // For the screen: shown(). The picture here is for the tests.
   int runFrame(uint32_t *picture, int16_t *sound, int maxFrames);

   // What the player sees after runFrame, until the next call of anything here.
   const VIP_Shown &shown();
   void setButtons(uint16_t buttons);
   void setLowBattery(bool low);

   size_t stateSize();
   bool saveState(std::vector<uint8_t> &out);
   bool loadState(const uint8_t *data, size_t size);
   void saveSound(SoundTail &out);
   void loadSound(const SoundTail &in);
   // The frames between these two did not happen: the game, its sound and its colours go on from here.
   bool lookAhead(std::vector<uint8_t> &present, SoundTail &sound);
   void lookBack(const std::vector<uint8_t> &present, const SoundTail &sound);

   uint8_t *saveRam();
   uint8_t *workRam();
   uint8_t *rom();
   size_t romSize(); // mirrored up to 64 KB at least
   // To be told after writing to one of these three: instructions may have changed. address: as the console sees it.
   void changed(uint32_t address, uint32_t size);
}
