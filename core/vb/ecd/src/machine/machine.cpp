/* The machine around the chips: memory map, events, frames and save states.
 *
 * From Mednafen (libretro.cpp of its Virtual Boy core):
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

/* Changed for EmuCoreD: the interface of machine.h in place of a front end's. */

#include "machine.h"

#include <algorithm>
#include <cstring>

#include "../base/masmem.h"
#include "../base/state.h"
#include "../base/state_helpers.h"
#include "../colour/tile_tags.h"
#include "../cpu/cpu.h"
#include "../io/input.h"
#include "../io/timer.h"
#include "../sound/vsu.h"
#include "../video/vip.h"
#include "vb.h"

static Blip_Buffer sbuf[2];

static std::unique_ptr<vb::Cpu> Processor;

/* A plain region needs some bytes behind it (cpu.h). */
static std::vector<uint8> Memory[3];
static uint8 *WRAM  = NULL;
static uint8 *GPRAM = NULL;
static uint8 *GPROM = NULL;
static uint32 GPROM_Mask;

static uint32 VSU_CycleFix;

static uint8 WCR;

static int32 next_vip_ts, next_timer_ts, next_input_ts;

static uint32 IRQ_Asserted;

static uint16 Buttons;
static bool LowBattery;

static INLINE void RecalcIntLevel(void)
{
   int i, ilevel = -1;

   for(i = 4; i >= 0; i--)
   {
      if(IRQ_Asserted & (1 << i))
      {
         ilevel = i;
         break;
      }
   }

   Processor->setInterrupt(ilevel);
}

extern "C" void VBIRQ_Assert(int source, bool assert)
{
   IRQ_Asserted &= ~(1 << source);

   if(assert)
      IRQ_Asserted |= 1 << source;

   RecalcIntLevel();
}

static uint8 HWCTRL_Read(v810_timestamp_t &timestamp, uint32 A)
{
   /* HWCtrl Bogus Read? */
   if(A & 0x3)
      return 0;

   switch(A & 0xFF)
   {
      case 0x18:
      case 0x1C:
      case 0x20:
         return TIMER_Read(timestamp, A);
      case 0x24:
         return WCR | 0xFC;
      case 0x10:
      case 0x14:
      case 0x28:
         return VBINPUT_Read(timestamp, A);
   }

   return 0;
}

static void HWCTRL_Write(v810_timestamp_t &timestamp, uint32 A, uint8 V)
{
   /* HWCtrl Bogus Write? */
   if(A & 0x3)
      return;

   switch(A & 0xFF)
   {
      case 0x18:
      case 0x1C:
      case 0x20:
         TIMER_Write(timestamp, A, V);
         break;
      case 0x24:
         WCR = V & 0x3;
         break;
      case 0x10:
      case 0x14:
      case 0x28:
         VBINPUT_Write(timestamp, A, V);
         break;
   }
}

static void SkipPolls(v810_timestamp_t &timestamp, uint32 value);

/* The processor handles RAM and ROM by itself (cpu.h): what comes here are the chips, writes to the ROM, and nothing. */
static uint8 MemRead8(v810_timestamp_t &timestamp, uint32 A)
{
   A &= (1 << 27) - 1;

   switch(A >> 24)
   {
      case 0:
         return VIP_Read8(timestamp, A);
      case 2:
      {
         const uint8 value = HWCTRL_Read(timestamp, A);
         SkipPolls(timestamp, value);
         return value;
      }
   }
   return 0;
}

/* Idle-loop skip. Games wait for the VIP by reading
 * XPSTTS (or for the pad and the timer by reading theirs) in a tight loop: Wario Land read it 29 000 times a frame, about
 * 17 % of the time on a Cortex-A7. When the same instruction reads the same
 * value again, with every program register as before and no memory written
 * in between, the loop has no effect but time. Advance the clock by whole
 * loop periods, staying before the next event and the next SBOUT change,
 * so the loop reads the same values at the same cycle phase as it would
 * have: emulation is unchanged, the host skips the iterations. */
static uint32 MemWriteCount;
static struct
{
   bool valid, regs_valid;
   uint32 pc, writes, regs[32];
   uint32 value;
   v810_timestamp_t ts;
} IdlePoll;

static void IdlePollReset(void)
{
   IdlePoll.valid = false;
   IdlePoll.regs_valid = false;
}

static NO_INLINE void SkipPolls(v810_timestamp_t &timestamp, uint32 value)
{
   const uint32 pc     = Processor->pc();
   if (Processor->wrote)
   {
      Processor->wrote = 0;
      MemWriteCount++;
   }
   const uint32 writes = MemWriteCount;
   const uint32 *regs  = Processor->registers();

   /* Cheap checks first. The 128-byte register snapshot is taken only once
    * a loop repeats them, so loops doing real work (writing memory every
    * round) do not pay for it; skipping then starts one round later. */
   if (IdlePoll.valid && IdlePoll.pc == pc && IdlePoll.value == value && IdlePoll.writes == writes)
   {
      if (IdlePoll.regs_valid && !memcmp(IdlePoll.regs, regs, sizeof(IdlePoll.regs)))
      {
         const v810_timestamp_t period = timestamp - IdlePoll.ts;
         v810_timestamp_t limit = Processor->nextEvent;
         const int32 sbout = VIP_PollLimit(timestamp);

         const v810_timestamp_t tick = TIMER_NextTick(timestamp);

         if (sbout < limit)
            limit = sbout;
         if (tick < limit)
            limit = tick;
         if (period > 0 && period < 256 && limit > timestamp)
         {
            const int32 skip = (limit - 1 - timestamp) / period;
            if (skip > 0)
               timestamp += skip * period;
         }
      }
      else
      {
         memcpy(IdlePoll.regs, regs, sizeof(IdlePoll.regs));
         IdlePoll.regs_valid = true;
      }
      IdlePoll.ts = timestamp;
      return;
   }
   IdlePoll.valid      = true;
   IdlePoll.regs_valid = false;
   IdlePoll.pc         = pc;
   IdlePoll.value      = value;
   IdlePoll.writes     = writes;
   IdlePoll.ts         = timestamp;
}

static uint16 MemRead16(v810_timestamp_t &timestamp, uint32 A)
{
   A &= (1 << 27) - 1;

   switch(A >> 24)
   {
      case 0:
         if((A & 0x7FFFF) == 0x5F840)
         {
            const uint16 value = VIP_Read16(timestamp, A);
            SkipPolls(timestamp, value);
            return value;
         }
         return VIP_Read16(timestamp, A);
      case 2:
      {
         const uint16 value = HWCTRL_Read(timestamp, A);
         SkipPolls(timestamp, value);
         return value;
      }
   }
   return 0;
}

static void MemWrite8(v810_timestamp_t &timestamp, uint32 A, uint8 V)
{
   MemWriteCount++;
   A &= (1 << 27) - 1;

   switch(A >> 24)
   {
      case 0:
         VIP_Write8(timestamp, A, V);
         break;
      case 1:
         VSU_Write((timestamp + VSU_CycleFix) >> 2, A, V);
         break;
      case 2:
         HWCTRL_Write(timestamp, A, V);
         break;
   }
}

static void MemWrite16(v810_timestamp_t &timestamp, uint32 A, uint16 V)
{
   MemWriteCount++;
   A &= (1 << 27) - 1;

   switch(A >> 24)
   {
      case 0:
         VIP_Write16(timestamp, A, V);
         break;
      case 1:
         VSU_Write((timestamp + VSU_CycleFix) >> 2, A, V);
         break;
      case 2:
         HWCTRL_Write(timestamp, A, V);
         break;
   }
}

static void FixNonEvents(void)
{
   if(next_vip_ts & 0x40000000)
      next_vip_ts   = VB_EVENT_NONONO;

   if(next_timer_ts & 0x40000000)
      next_timer_ts = VB_EVENT_NONONO;

   if(next_input_ts & 0x40000000)
      next_input_ts = VB_EVENT_NONONO;
}

static void EventReset(void)
{
   next_vip_ts   = VB_EVENT_NONONO;
   next_timer_ts = VB_EVENT_NONONO;
   next_input_ts = VB_EVENT_NONONO;
}

static INLINE int32 CalcNextTS(void)
{
   int32 next_timestamp = next_vip_ts;

   if(next_timestamp > next_timer_ts)
      next_timestamp  = next_timer_ts;

   if(next_timestamp > next_input_ts)
      next_timestamp  = next_input_ts;

   return next_timestamp;
}

static void RebaseTS(const v810_timestamp_t timestamp)
{
   next_vip_ts   -= timestamp;
   next_timer_ts -= timestamp;
   next_input_ts -= timestamp;
}

extern "C" void VB_SetEvent(const int type,
      const v810_timestamp_t next_timestamp)
{
   if      (type == VB_EVENT_VIP)
      next_vip_ts = next_timestamp;
   else if (type == VB_EVENT_TIMER)
      next_timer_ts = next_timestamp;
   else if (type == VB_EVENT_INPUT)
      next_input_ts = next_timestamp;

   if(next_timestamp < Processor->nextEvent)
      Processor->nextEvent = next_timestamp;
}

static int32 EventHandler(const v810_timestamp_t timestamp)
{
   if (timestamp >= next_vip_ts)
      next_vip_ts = VIP_Update(timestamp);
   if (timestamp >= next_timer_ts)
      next_timer_ts = TIMER_Update(timestamp);
   if (timestamp >= next_input_ts)
      next_input_ts = VBINPUT_Update(timestamp);

   return CalcNextTS();
}

static void ForceEventUpdates(const v810_timestamp_t timestamp)
{
   next_vip_ts   = VIP_Update(timestamp);
   next_timer_ts = TIMER_Update(timestamp);
   next_input_ts = VBINPUT_Update(timestamp);

   Processor->nextEvent = CalcNextTS();
}

static void VB_Power(void)
{
   IdlePollReset();
   memset(WRAM, 0, 65536);

   VIP_Power();
   VSU_Power();
   TIMER_Power();
   VBINPUT_Power();

   /* The sound buffers keep their fractional position and level, which would carry over a reset. */
   for(Blip_Buffer &buffer : sbuf)
      Blip_Buffer_clear(&buffer, 1);

   EventReset();
   IRQ_Asserted = 0;
   RecalcIntLevel();
   Processor->reset();

   VSU_CycleFix = 0;
   WCR = 0;

   ForceEventUpdates(0);
}

extern "C" void VB_ExitLoop(void)
{
   Processor->stop();
}

extern "C" int StateAction(StateMem *sm, int load, int data_only)
{
   IdlePollReset();
   const v810_timestamp_t timestamp = Processor->clock;
   int ret = 1;

   SFORMAT StateRegs[] =
   {
      SFARRAY(WRAM, 65536),
      SFARRAY(GPRAM, 65536),
      SFVARN(WCR, "WCR"),
      SFVARN(IRQ_Asserted, "IRQ_Asserted"),
      SFVARN(VSU_CycleFix, "VSU_CycleFix"),
      SFEND
   };

   ret &= EcdState_Action(sm, load, data_only, StateRegs, "MAIN", false);
   ret &= Processor->stateAction(sm, load, data_only);
   ret &= VSU_StateAction(sm, load, data_only);
   ret &= TIMER_StateAction(sm, load, data_only);
   ret &= VBINPUT_StateAction(sm, load, data_only);
   ret &= VIP_StateAction(sm, load, data_only);

   /* The times of the next events are not in a state. */
   if(load)
   {
      Processor->invalidate(5 << 24, 65536);
      Processor->invalidate(6 << 24, 65536);
      /* A remainder below 4: more, from a damaged state, would point past the sound buffer. */
      VSU_CycleFix &= 3;
      ForceEventUpdates(timestamp);
   }
   return ret;
}

namespace vb
{
   static size_t KnownStateSize;
   static MakeProcessor Make = createRecompiler;

   void setProcessor(MakeProcessor make) { Make = make; }
   const char *processorName() { return Processor ? Processor->name() : "none"; }

   void unload()
   {
      if(!Processor)
         return;
      tile_tags_set_detail(TILE_TAGS_OFF);
      Processor.reset();
      WRAM = GPRAM = GPROM = NULL;
      for(auto &memory : Memory)
         std::vector<uint8>().swap(memory);
      for(Blip_Buffer &buffer : sbuf)
      {
         Blip_Buffer_deinit(&buffer);
         buffer.buffer = NULL;
      }
   }

   bool load(const uint8_t *data, size_t size)
   {
      if(size < kMinRom || size > kMaxRom || (size & (size - 1)))
         return false;
      unload();

      constexpr size_t kBehind = 1024;
      GPROM_Mask = std::max<uint32>(65536, (uint32)size) - 1;
      Memory[0].assign(65536 + kBehind, 0);
      Memory[1].assign(65536 + kBehind, 0);
      Memory[2].assign((size_t)GPROM_Mask + 1 + kBehind, 0);
      WRAM  = Memory[0].data();
      GPRAM = Memory[1].data();
      GPROM = Memory[2].data();
      for(size_t i = 0; i <= GPROM_Mask; i += size)
         memcpy(GPROM + i, data, size);

      CpuBus bus;
      bus.region[5] = {WRAM, 0xFFFF, true};
      bus.region[6] = {GPRAM, 0xFFFF, true};
      bus.region[7] = {GPROM, GPROM_Mask, false};
      bus.window[0] = {0x20000, 0x20000};
      bus.window[1] = {0x78000, 0x8000};
      VIP_Memories(&bus.window[0].base, &bus.window[1].base, &bus.window[0].changes);
      bus.window[1].changes = bus.window[0].changes;
      bus.read8     = MemRead8;
      bus.read16    = MemRead16;
      bus.write8    = MemWrite8;
      bus.write16   = MemWrite16;
      Processor     = Make(bus);
      if(!Processor)
         Processor = createInterpreter(bus);

      for(Blip_Buffer &buffer : sbuf)
      {
         Blip_Buffer_init(&buffer);
         if(Blip_Buffer_set_sample_rate(&buffer, kSampleRate, 50))
         {
            unload();
            return false;
         }
         Blip_Buffer_set_clock_rate(&buffer, (long)(VB_MASTER_CLOCK / 4));
         Blip_Buffer_bass_freq(&buffer, 20);
      }

      VIP_Init();
      VSU_Init(&sbuf[0], &sbuf[1]);
      Buttons    = 0;
      LowBattery = false;
      VBINPUT_Set(0, false);
      VB_Power();

      tile_tags_reset();
      KnownStateSize = 0;
      return true;
   }

   void reset()
   {
      VB_Power();
      tile_tags_reset();
   }

   int runFrame(uint32_t *picture, int16_t *sound, int maxFrames)
   {
      int frames = 0;

      VBINPUT_Set(Buttons, LowBattery);
      VBINPUT_Frame();
      VIP_StartFrame(picture);

      Processor->run(EventHandler);
      const v810_timestamp_t timestamp = Processor->clock;

      FixNonEvents();
      ForceEventUpdates(timestamp);

      const int32 sound_time = (timestamp + VSU_CycleFix) >> 2;
      VSU_EndFrame(sound_time);
      for(int side = 0; side < 2; side++)
      {
         Blip_Buffer_end_frame(&sbuf[side], sound_time);
         frames = (int)Blip_Buffer_read_samples(&sbuf[side], sound + side, maxFrames);
      }
      VSU_CycleFix = (timestamp + VSU_CycleFix) & 3;

      TIMER_ResetTS();
      VBINPUT_ResetTS();
      VIP_ResetTS();
      RebaseTS(timestamp);
      Processor->rebase(timestamp);
      IdlePollReset(); /* its times are of the frame that ended */
      return frames;
   }

   const VIP_Shown &shown() { return *VIP_WhatIsShown(); }
   void setButtons(uint16_t buttons) { Buttons = buttons; }
   void setLowBattery(bool low) { LowBattery = low; }

   size_t stateSize()
   {
      if(!KnownStateSize)
      {
         StateMem count = {};
         count.fixed    = 1;
         if(EcdState_Save(&count, 0, 0, NULL, NULL, NULL))
            KnownStateSize = count.len;
      }
      return KnownStateSize;
   }

   bool saveState(std::vector<uint8_t> &out)
   {
      const size_t size = stateSize();
      if(!size)
         return false;
      out.resize(size);
      StateMem st = {};
      st.data     = out.data();
      st.malloced = (uint32)size;
      st.fixed    = 1;
      return EcdState_Save(&st, 0, 0, NULL, NULL, NULL) && st.len == size;
   }

   static bool Ahead;

   bool lookAhead(std::vector<uint8_t> &present, SoundTail &sound)
   {
      if(!saveState(present))
         return false;
      saveSound(sound);
      tile_tags_look_ahead(true);
      Ahead = true;
      return true;
   }

   void lookBack(const std::vector<uint8_t> &present, const SoundTail &sound)
   {
      loadState(present.data(), present.size());
      loadSound(sound);
      tile_tags_look_ahead(false);
      Ahead = false;
   }

   bool loadState(const uint8_t *data, size_t size)
   {
      if(size != stateSize() || !size)
         return false;
      /* The frame buffers will hold what the state has, which the tile tags did not see drawn. Going back and looking
       * ahead load states a frame or two away, whose pixels are nearly the same, so their tags still fit; a buffer
       * that changed a lot loses its tags until the game draws it again. */
      constexpr size_t kBuffer = 0x6000;
      static uint8 before[4 * kBuffer];
      const bool tags = tile_tags_get_detail() != TILE_TAGS_OFF && !Ahead; /* looking ahead leaves them alone */
      if(tags)
         memcpy(before, VIP_FrameBuffers(), sizeof(before));

      StateMem st = {};
      st.data     = const_cast<uint8_t *>(data);
      st.len      = (uint32)size;
      if(!EcdState_Load(&st, 0, 0))
         return false;

      for(unsigned b = 0; tags && b < 4; b++)
      {
         const uint8 *was = before + b * kBuffer, *is = VIP_FrameBuffers() + b * kBuffer;
         size_t changed = 0, drawn_was = 0, drawn_is = 0;
         for(size_t i = 0; i < kBuffer; i++)
         {
            changed   += was[i] != is[i];
            drawn_was += was[i] != 0;
            drawn_is  += is[i] != 0;
         }
         if(changed > 64 && changed * 4 > std::max(drawn_was, drawn_is))
            tile_tags_forget_buffer(b >> 1, b & 1);
      }
      return true;
   }

   static size_t SoundBytes() { return (sbuf[0].buffer_size + blip_buffer_extra_) * sizeof(*sbuf[0].buffer); }

   void saveSound(SoundTail &out)
   {
      const size_t length = SoundBytes();
      out.bytes.resize(2 * (sizeof(Blip_Buffer) + length) + sizeof(int32) * 12);
      uint8_t *p = out.bytes.data();
      for(const Blip_Buffer &buffer : sbuf)
      {
         memcpy(p, &buffer, sizeof(buffer));
         memcpy(p + sizeof(buffer), buffer.buffer, length);
         p += sizeof(buffer) + length;
      }
      memcpy(p, VSU_LastOutput(), sizeof(int32) * 12);
   }

   void loadSound(const SoundTail &in)
   {
      const size_t length = SoundBytes();
      if(in.bytes.size() != 2 * (sizeof(Blip_Buffer) + length) + sizeof(int32) * 12)
         return;
      const uint8_t *p = in.bytes.data();
      for(Blip_Buffer &buffer : sbuf)
      {
         memcpy(&buffer, p, sizeof(buffer));
         memcpy(buffer.buffer, p + sizeof(buffer), length);
         p += sizeof(buffer) + length;
      }
      memcpy(VSU_LastOutput(), p, sizeof(int32) * 12);
   }

   uint8_t *saveRam() { return GPRAM; }
   uint8_t *workRam() { return WRAM; }
   uint8_t *rom() { return GPROM; }
   size_t romSize() { return (size_t)GPROM_Mask + 1; }
   void changed(uint32_t address, uint32_t size) { Processor->invalidate(address, size); }
}
