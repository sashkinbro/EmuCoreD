/* Mednafen - Multi-system Emulator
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

/* Changed for EmuCoreD: one picture layout (both eyes side by side, each pixel tagged with its shade and the
 * brightness), drawn at once when the frame starts; tile tags for the colours; NEON. */

#include <arm_neon.h>
#include <math.h>
#include <string.h>

#include "../machine/vb.h"
#include "shown.h"
#include "vip.h"

#include "../base/math_ops.h"
#include "../base/masmem.h"
#include "../base/state_helpers.h"
#include "../colour/tile_tags.h"

static uint8 FB[2][2][0x6000];
static uint32 Changes[2]; /* how often each buffer was written to */
const uint8_t *VIP_FrameBuffers(void) { return &FB[0][0][0]; }
static uint16 CHR_RAM[0x8000 / sizeof(uint16)];
static uint16 DRAM[0x20000 / sizeof(uint16)];

/* Helper functions for the V810 VIP RAM read/write handlers.
 *  "Memory Array 16 (Write/Read) (16/8)" */
#define VIP__GETP16(array, address) ( (uint16 *)&((uint8 *)(array))[(address)] )

#define VIP__GETP8(array, address) ( &((uint8 *)(array))[(address)] )

/* What a drawing is made from (both memories, palettes, sprite groups, background): another number after every change. */
static uint64 Source = 1;
/* From which of them each block of each buffer was drawn; 0: not known, or something was written over it. */
static uint64 DrawnFrom[2][28];

static INLINE void VIP_MA16W16(uint16 *array, const uint32 v810_address, const uint16 value)
{
   uint16 *at = VIP__GETP16(array, v810_address);
   Source    += *at != value;
   *at        = value;
}

static INLINE uint16 VIP_MA16R16(uint16 *array, const uint32 v810_address)
{
   return *(VIP__GETP16(array, v810_address));
}

static INLINE void VIP_MA16W8(uint16 *array, const uint32 v810_address, const uint8 value)
{
   uint8 *at = VIP__GETP8(array, v810_address);
   Source   += *at != value;
   *at       = value;
}

static INLINE uint8 VIP_MA16R8(uint16 *array, const uint32 v810_address)
{
   return *(VIP__GETP8(array, v810_address));
}


#define INT_SCAN_ERR	0x0001
#define INT_LFB_END	0x0002
#define INT_RFB_END	0x0004
#define INT_GAME_START	0x0008
#define INT_FRAME_START	0x0010

#define INT_SB_HIT	0x2000
#define INT_XP_END	0x4000
#define INT_TIME_ERR	0x8000

static uint16 InterruptPending;
static uint16 InterruptEnable;

static uint8 BRTA, BRTB, BRTC, REST;
static uint8 Repeat;

static int32 BrightnessCache[4];
static uint8 GreyLUT[256];
/* Per shade: B, G, R of its brightness, then a tag: bits 0-1 the shade, 2-7 the brightest shade's level / 4. */
static uint32 BrightCLUT[4];

static void MakeGreyLUT(void)
{
   unsigned i;
   /* TODO: Use correct gamma curve, instead of approximation. */
   for(i = 0; i < 256; i++)
      GreyLUT[i] = (uint8)(int)(pow((double)i / 255, 1.0 / 2.2) * 255);
}

static void RecalcBrightnessCache(void)
{
   unsigned i;
   int32 CumulativeTime = (BRTA + 1 + BRTB + 1 + BRTC + 1 + REST + 1) + 1;
   int32 MaxTime = 128;

   BrightnessCache[0] = 0;
   BrightnessCache[1] = 0;
   BrightnessCache[2] = 0;
   BrightnessCache[3] = 0;

   for(i = 0; i < Repeat + 1; i++)
   {
      int32 btemp[4];

      if((i * CumulativeTime) >= MaxTime)
         break;

      btemp[1] = (i * CumulativeTime) + BRTA;
      if(btemp[1] > MaxTime)
         btemp[1] = MaxTime;
      btemp[1] -= (i * CumulativeTime);
      if(btemp[1] < 0)
         btemp[1] = 0;


      btemp[2] = (i * CumulativeTime) + BRTA + 1 + BRTB;
      if(btemp[2] > MaxTime)
         btemp[2] = MaxTime;
      btemp[2] -= (i * CumulativeTime) + BRTA + 1;
      if(btemp[2] < 0)
         btemp[2] = 0;

      btemp[3] = (i * CumulativeTime) + BRTA + BRTB + BRTC + 1;
      if(btemp[3] > MaxTime)
         btemp[3] = MaxTime;
      btemp[3] -= (i * CumulativeTime) + 1;
      if(btemp[3] < 0)
         btemp[3] = 0;

      BrightnessCache[1] += btemp[1];
      BrightnessCache[2] += btemp[2];
      BrightnessCache[3] += btemp[3];
   }
   for(i = 0; i < 4; i++)
   {
      BrightnessCache[i] = 255 * BrightnessCache[i] / MaxTime;
      BrightCLUT[i] = GreyLUT[BrightnessCache[i]] * 0x010101u;
   }
   for(i = 0; i < 4; i++)
      BrightCLUT[i] |= (i << 24) | ((uint32)(BrightnessCache[3] >> 2) << 26);
}

static uint16 FRMCYC;

static uint16 DPCTRL;
static bool DisplayActive;

#define XPCTRL_XP_RST	0x0001
#define XPCTRL_XP_EN	0x0002
static uint16 XPCTRL;
static uint16 SBCMP;	/* Derived from XPCTRL */

static uint16 SPT[4];	/* SPT0~SPT3, 5f848~5f84e */

/* Half a character row (four 2-bit pixels, one byte of CHR data) drawn in one
 * go: PLT_RowMask is 0xFF per opaque pixel, *_Row the palette value there, both
 * in store order and indexed [hflip][byte]. Flipped, the high byte comes first
 * and its pixels run from bit 6 down. */
static uint8 PLT_RowMask[2][256][4];

static void Build_PLT_Row(uint8 row[2][256][4], uint8 mask[2][256][4], const uint8 *cache)
{
   unsigned f, b, i;
   for(f = 0; f < 2; f++)
      for(b = 0; b < 256; b++)
         for(i = 0; i < 4; i++)
         {
            unsigned px = (b >> (f ? (6 - i * 2) : (i * 2))) & 3;
            row[f][b][i] = px ? cache[px] : 0;
            if(mask)
               mask[f][b][i] = px ? 0xFF : 0;
         }
}

static uint16 GPLT[4];
static uint8 GPLT_Cache[4][4];
static uint8 GPLT_Row[4][2][256][4];

static void Recalc_GPLT_Cache(int which)
{
   unsigned i;
   for(i = 0; i < 4; i++)
      GPLT_Cache[which][i] = (GPLT[which] >> (i * 2)) & 3;
   Build_PLT_Row(GPLT_Row[which], NULL, GPLT_Cache[which]);
}

static uint16 JPLT[4];
static uint8 JPLT_Cache[4][4];
static uint8 JPLT_Row[4][2][256][4];

static void Recalc_JPLT_Cache(int which)
{
   unsigned i;
   for(i = 0; i < 4; i++)
      JPLT_Cache[which][i] = (JPLT[which] >> (i * 2)) & 3;
   Build_PLT_Row(JPLT_Row[which], NULL, JPLT_Cache[which]);
}


static uint16 BKCOL;

static int32 last_ts;

static int32 Column;
static int32 ColumnCounter;

static int32 DisplayRegion;
static bool DisplayFB;

static int32 GameFrameCounter;

static int32 DrawingCounter;
static bool DrawingActive;
static bool DrawingFB;
static uint32 DrawingBlock;
static int32 SB_Latch;
static int32 SBOUT_InactiveTime;

static void CheckIRQ(void)
{
   VBIRQ_Assert(VBIRQ_SOURCE_VIP, (bool)(InterruptEnable & InterruptPending));
}


void VIP_Init(void)
{
   MakeGreyLUT();

   {
      static const uint8 opaque[4] = { 0, 0xFF, 0xFF, 0xFF };
      uint8 scratch[2][256][4];
      Build_PLT_Row(scratch, PLT_RowMask, opaque);
   }
}

void VIP_Power(void)
{
   unsigned i;

   Repeat = 0;
   SB_Latch = 0;
   SBOUT_InactiveTime = -1;
   last_ts = 0;

   Column = 0;
   ColumnCounter = 259;

   DisplayRegion = 0;
   DisplayFB = 0;

   GameFrameCounter = 0;

   DrawingCounter = 0;
   DrawingActive = false;
   DrawingFB = 0;
   DrawingBlock = 0;

   DPCTRL = 2;
   DisplayActive = false;


   memset(FB, 0, 0x6000 * 2 * 2);
   memset(DrawnFrom, 0, sizeof(DrawnFrom));
   Source++;
   Changes[0]++;
   Changes[1]++;
   memset(CHR_RAM, 0, 0x8000);
   memset(DRAM, 0, 0x20000);

   InterruptPending = 0;
   InterruptEnable = 0;

   BRTA = 0;
   BRTB = 0;
   BRTC = 0;
   REST = 0;

   FRMCYC = 0;

   XPCTRL = 0;
   SBCMP = 0;

   for(i = 0; i < 4; i++)
   {
      SPT[i] = 0;
      GPLT[i] = 0;
      JPLT[i] = 0;

      Recalc_GPLT_Cache(i);
      Recalc_JPLT_Cache(i);
   }

   BKCOL = 0;
}

/* All blocks of this drawing so far were there already. */
static bool Kept;

/* Before a drawing is given up. */
static void StopDrawing(void)
{
   if(!DrawingActive || !Kept || !DrawingBlock)
      return;
   /* The blocks it did not reach are from an earlier one, and the colours do not count those. */
   memset(&DrawnFrom[DrawingFB][DrawingBlock], 0, (28 - DrawingBlock) * sizeof(DrawnFrom[0][0]));
   tile_tags_stop(DrawingFB, DrawingBlock);
}

/* True: the next block is in its buffer as it would be drawn now. */
static bool KeepBlock(void)
{
   static uint64 Tags;
   if(Tags != tile_tags_settings)
   {
      Tags = tile_tags_settings;
      memset(DrawnFrom, 0, sizeof(DrawnFrom));
   }
   if(DrawingBlock == 0)
      Kept = true;
   /* The tags of one drawing belong together. */
   if(DrawnFrom[DrawingFB][DrawingBlock] == Source && (Kept || tile_tags_get_detail() == TILE_TAGS_OFF))
   {
      if(DrawingBlock == 0)
         tile_tags_keep_pass(DrawingFB);
      return true;
   }
   Kept = false;
   DrawnFrom[DrawingFB][DrawingBlock] = Source;
   return false;
}

static INLINE uint16 ReadRegister(int32 timestamp, uint32 A)
{
   uint16_t ret = 0;

   switch(A & 0xFE)
   {
      case 0x00:
         ret = InterruptPending;
         break;

      case 0x02:
         ret = InterruptEnable;
         break;

      case 0x20:
         ret = DPCTRL & 0x702;
         if((DisplayRegion & 1) && DisplayActive)
         {
            unsigned int DPBSY = 1 << ((DisplayRegion >> 1) & 1);

            if(DisplayFB)
               DPBSY <<= 2;

            ret |= DPBSY << 2;
         }
         ret |= 1 << 6;
         break;

         /* Note: Upper bits of BRTA, BRTB, BRTC, and REST(?) are 0 when read(on real hardware) */
      case 0x24:
         ret = BRTA;
         break;

      case 0x26:
         ret = BRTB;
         break;

      case 0x28:
         ret = BRTC;
         break;

      case 0x2A:
         ret = REST;
         break;

      case 0x30:
         ret = 0xFFFF;
         break;

      case 0x40:
         ret = XPCTRL & 0x2;
         if(DrawingActive)
         {
            ret |= (1 + DrawingFB) << 2;
         }
         if(timestamp < SBOUT_InactiveTime)
         {
            ret |= 0x8000;
            ret |= /*DrawingBlock*/SB_Latch << 8;
         }
         break;     /* XPSTTS, read-only */

      case 0x44:
         ret = 2;	/* VIP version.  2 is a known valid version, while the validity of other numbers is unknown, so we'll just go with 2. */
         break;

      case 0x48:
      case 0x4a:
      case 0x4c:
      case 0x4e:
         ret = SPT[(A >> 1) & 3];
         break;

      case 0x60:
      case 0x62:
      case 0x64:
      case 0x66:
         ret = GPLT[(A >> 1) & 3];
         break;

      case 0x68:
      case 0x6a:
      case 0x6c:
      case 0x6e:
         ret = JPLT[(A >> 1) & 3];
         break;

      case 0x70:
         ret = BKCOL;
         break;
   }

   return(ret);
}

static INLINE void WriteRegister(int32 timestamp, uint32 A, uint16 V)
{
   switch(A & 0xFE)
   {
      case 0x00:
         break; /* Interrupt pending, read-only */
      case 0x02:
         InterruptEnable = V & 0xE01F;
         CheckIRQ();
         break;
      case 0x04:
         InterruptPending &= ~V;
         CheckIRQ();
         break;

      case 0x20:
         break; /* Display control, read-only. */

      case 0x22:
         DPCTRL = V & (0x703); /* Display-control, write-only */
         if(V & 1)
         {
            DisplayActive = false;
            InterruptPending &= ~(INT_TIME_ERR | INT_FRAME_START | INT_GAME_START | INT_RFB_END | INT_LFB_END | INT_SCAN_ERR);
            CheckIRQ();
         }
         break;

      case 0x24:
         BRTA = V & 0xFF;	/* BRTA */
         RecalcBrightnessCache();
         break;

      case 0x26:
         BRTB = V & 0xFF;	/* BRTB */
         RecalcBrightnessCache();
         break;

      case 0x28:
         BRTC = V & 0xFF;	/* BRTC */
         RecalcBrightnessCache();
         break;

      case 0x2A:
         REST = V & 0xFF;	/* REST */
         RecalcBrightnessCache();
         break;

      case 0x2E:
         FRMCYC = V & 0xF;	/* FRMCYC, write-only? */
         break;

      case 0x30:
         break;	/* CTA, read-only( */

      case 0x40:
         break;	/* XPSTTS, read-only */

      case 0x42:
         XPCTRL = V & 0x0002;	/* XPCTRL, write-only */
         SBCMP = (V >> 8) & 0x1F;

         if(V & 1)
         {
            StopDrawing();
            DrawingFB         = DisplayFB;
            DisplayFB        ^= 1;
            DrawingActive     = 0;
            DrawingCounter    = 0;
            InterruptPending &= ~(INT_SB_HIT | INT_XP_END | INT_TIME_ERR);
            CheckIRQ();
         }
         break;

      case 0x44:
         break;	/* Version Control, read-only? */

      case 0x48:
      case 0x4a:
      case 0x4c:
      case 0x4e:
         Source += SPT[(A >> 1) & 3] != (V & 0x3FF);
         SPT[(A >> 1) & 3] = V & 0x3FF;
         break;

      case 0x60:
      case 0x62:
      case 0x64:
      case 0x66:
         if(GPLT[(A >> 1) & 3] == (V & 0xFC))
            break;
         Source++;
         GPLT[(A >> 1) & 3] = V & 0xFC;
         Recalc_GPLT_Cache((A >> 1) & 3);
         break;

      case 0x68:
      case 0x6a:
      case 0x6c:
      case 0x6e:
         if(JPLT[(A >> 1) & 3] == (V & 0xFC))
            break;
         Source++;
         JPLT[(A >> 1) & 3] = V & 0xFC;
         Recalc_JPLT_Cache((A >> 1) & 3);
         break;

      case 0x70:
         Source += BKCOL != (V & 0x3);
         BKCOL = V & 0x3;
         break;
   }
}

/* Don't update the VIP state on reads/writes,
 * the event system will update it with enough precision
 * as far as VB software cares.
 */

uint8 VIP_Read8(int32 timestamp, uint32 A)
{
   switch(A >> 16)
   {
      case 0x0:
      case 0x1:
         if((A & 0x7FFF) >= 0x6000)
            return VIP_MA16R8(CHR_RAM, (A & 0x1FFF) | ((A >> 2) & 0x6000));
         return FB[(A >> 15) & 1][(A >> 16) & 1][A & 0x7FFF];
      case 0x2:
      case 0x3:
         return VIP_MA16R8(DRAM, A & 0x1FFFF);
      case 0x4:
      case 0x5:
         if(A >= 0x5E000)
            return ReadRegister(timestamp, A);
         break;
      case 0x6:
         break;

      case 0x7:
         if(A >= 0x8000)
            return VIP_MA16R8(CHR_RAM, A & 0x7FFF);
         break;
      default:
         break;
   }

   return 0;
}

void VIP_Memories(uint8 **dram, uint8 **chr, uint64 **changes)
{
   *dram    = (uint8 *)DRAM;
   *chr     = (uint8 *)CHR_RAM;
   *changes = &Source;
}

/* The latest timestamp up to which XPSTTS cannot change without an event:
 * its SBOUT bit flips at SBOUT_InactiveTime (idle-loop skip, machine.cpp). */
int32 VIP_PollLimit(int32 timestamp)
{
   return timestamp < SBOUT_InactiveTime ? SBOUT_InactiveTime : INT32_MAX;
}

uint16 VIP_Read16(int32 timestamp, uint32 A)
{
   switch(A >> 16)
   {
      case 0x0:
      case 0x1:
         if((A & 0x7FFF) >= 0x6000)
            return VIP_MA16R16(CHR_RAM, (A & 0x1FFF) | ((A >> 2) & 0x6000));
         return LoadU16_LE((uint16 *)&FB[(A >> 15) & 1][(A >> 16) & 1][A & 0x7FFF]);
      case 0x2:
      case 0x3:
         return VIP_MA16R16(DRAM, A & 0x1FFFF);
      case 0x4:
      case 0x5:
         if(A >= 0x5E000)
            return ReadRegister(timestamp, A);
         break;
      case 0x6:
         break;
      case 0x7:
         if(A >= 0x8000)
            return VIP_MA16R16(CHR_RAM, A & 0x7FFF);
         break;
      default:
         break;
   }

   return 0;
}

void VIP_Write8(int32 timestamp, uint32 A, uint8 V)
{
   switch(A >> 16)
   {
      case 0x0:
      case 0x1:
         if((A & 0x7FFF) >= 0x6000)
            VIP_MA16W8(CHR_RAM, (A & 0x1FFF) | ((A >> 2) & 0x6000), V);
         else
         {
            FB[(A >> 15) & 1][(A >> 16) & 1][A & 0x7FFF] = V;
            Changes[(A >> 15) & 1]++;
            if((A & 0x3E) < 56)
               DrawnFrom[(A >> 15) & 1][(A & 0x3E) >> 1] = 0;
            tile_tags_cpu_fb_write((A >> 15) & 1, (A >> 16) & 1, A & 0x7FFF, 1);
         }
         break;

      case 0x2:
      case 0x3:
         VIP_MA16W8(DRAM, A & 0x1FFFF, V);
         break;

      case 0x4:
      case 0x5:
         if(A >= 0x5E000)
            WriteRegister(timestamp, A, V);
         break;

      case 0x6:
         break;

      case 0x7:
         if(A >= 0x8000)
            VIP_MA16W8(CHR_RAM, A & 0x7FFF, V);
         break;
   }
}

void VIP_Write16(int32 timestamp, uint32 A, uint16 V)
{
   switch(A >> 16)
   {
      case 0x0:
      case 0x1:
         if((A & 0x7FFF) >= 0x6000)
            VIP_MA16W16(CHR_RAM, (A & 0x1FFF) | ((A >> 2) & 0x6000), V);
         else
         {
            StoreU16_LE((uint16 *)&FB[(A >> 15) & 1][(A >> 16) & 1][A & 0x7FFF], V);
            Changes[(A >> 15) & 1]++;
            if((A & 0x3E) < 56)
               DrawnFrom[(A >> 15) & 1][(A & 0x3E) >> 1] = 0;
            tile_tags_cpu_fb_write((A >> 15) & 1, (A >> 16) & 1, A & 0x7FFF, 2);
         }
         break;

      case 0x2:
      case 0x3:
         VIP_MA16W16(DRAM, A & 0x1FFFF, V);
         break;
      case 0x4:
      case 0x5:
         if(A >= 0x5E000)
            WriteRegister(timestamp, A, V);
         break;
      case 0x6:
         break;
      case 0x7:
         if(A >= 0x8000)
            VIP_MA16W16(CHR_RAM, A & 0x7FFF, V);
         break;
   }
}

static uint32 *Picture; /* where the frame goes: 768x224, the left eye first; NULL: nowhere */

void VIP_StartFrame(uint32 *picture)
{
   Picture = picture;
}

void VIP_ResetTS(void)
{
   if(SBOUT_InactiveTime >= 0)
      SBOUT_InactiveTime -= last_ts;
   last_ts = 0;
}

#include "vip_draw.inc"

static const uint8 Dark[384 * 64];
static VIP_Shown Shown = {0, {Dark, Dark}};
static bool ShownFB;
static uint32 ShownChange; /* of the buffer, when it was shown */

const VIP_Shown *VIP_WhatIsShown(void) { return &Shown; }

/* Both eyes of the frame that starts now. The console shows them column by column during the frame; showing them
 * at once is what the player sees anyway, a frame sooner. */
static void ShowPicture(void)
{
   static uint64_t Count;
   const uint8 save_Repeat = Repeat;
   uint32 shades[2][96][4];
   const bool was_on = Shown.eyes[0] != Dark;
   bool same;
   int lr, g;

   for(lr = 0; lr < 2; lr++)
   {
      tile_tags_display(DisplayFB, lr, DisplayActive);
      if(!DisplayActive)
      {
         memset(shades[lr], 0, sizeof(shades[lr]));
         continue;
      }
      for(g = 0; g < 96; g++)
      {
         const uint16 ctdata = VIP_MA16R16(DRAM, 0x1DFFE - (g * 2) - (lr ? 0 : 0x200));

         if((ctdata >> 8) != Repeat)
         {
            Repeat = ctdata >> 8;
            RecalcBrightnessCache();
         }
         memcpy(shades[lr][g], BrightCLUT, sizeof(BrightCLUT));
      }
   }
   if(Repeat != save_Repeat)
   {
      Repeat = save_Repeat;
      RecalcBrightnessCache();
   }

   same = Count && was_on == DisplayActive && !memcmp(shades, Shown.shades, sizeof(shades));
   if(same && DisplayActive && (DisplayFB != ShownFB || Changes[DisplayFB] != ShownChange))
      /* The game drew it again, perhaps the same: the other buffer still has the last one if nothing changed there. */
      same = DisplayFB != ShownFB && Changes[ShownFB] == ShownChange && !memcmp(FB[0], FB[1], sizeof(FB[0]));
   if(!same)
   {
      Shown.number = ++Count;
      memcpy(Shown.shades, shades, sizeof(shades));
   }
   for(lr = 0; lr < 2; lr++)
      Shown.eyes[lr] = DisplayActive ? FB[DisplayFB][lr] : Dark;
   ShownFB     = DisplayFB;
   ShownChange = Changes[DisplayFB];
   if(Picture)
      for(lr = 0; lr < 2; lr++)
         VIP_Paint(Shown.eyes[lr], Shown.shades[lr], Picture + lr * 384, 768);
}

static void DrawBlock(void)
{
   ECD_ALIGN(16) uint8 DrawingBuffers[2][512 * 8];	/* Don't decrease this from 512 unless you adjust vip_draw.inc(including areas that draw off-visible >= 384 and >= -7 for speed reasons) */
   int lr;

   tile_tags_begin_block(DrawingBuffers[0], CHR_RAM, DRAM, DrawingBlock, DrawingFB, &JPLT_Cache[0][0], Source);
   VIP_DrawBlock(DrawingBlock, DrawingBuffers[0] + 8, DrawingBuffers[1] + 8);

   for(lr = 0; lr < 2; lr++)
   {
      const uint8 *src = DrawingBuffers[lr] + 8;
      uint8 *target    = FB[DrawingFB][lr] + DrawingBlock * 2;
      int x;

      for(x = 0; x < 384; x += 16, src += 16, target += 16 * 64)
      {
         uint8x16_t upper = vld1q_u8(src), lower = vld1q_u8(src + 4 * 512);
         uint8x16x2_t both;
         uint16 columns[16];
         int i;
         upper = vsliq_n_u8(upper, vld1q_u8(src + 512), 2);
         upper = vsliq_n_u8(upper, vld1q_u8(src + 2 * 512), 4);
         upper = vsliq_n_u8(upper, vld1q_u8(src + 3 * 512), 6);
         lower = vsliq_n_u8(lower, vld1q_u8(src + 5 * 512), 2);
         lower = vsliq_n_u8(lower, vld1q_u8(src + 6 * 512), 4);
         lower = vsliq_n_u8(lower, vld1q_u8(src + 7 * 512), 6);
         both  = vzipq_u8(upper, lower);
         vst1q_u8((uint8 *)columns, both.val[0]);
         vst1q_u8((uint8 *)&columns[8], both.val[1]);
         for(i = 0; i < 16; i++)
            memcpy(target + i * 64, &columns[i], 2);
      }
   }
   Changes[DrawingFB]++;
}

/* The last column of the right eye that reads the table of columns. */
#define LAST_READING 380

/* Clocks until a column ends with which something happens that a game can see: a block is drawn, an eye or a pause ends.
 * What it cannot see, the column, is caught up with then. */
static int32 ClocksToNews(void)
{
   const int32 column = DisplayRegion == 3 && Column <= LAST_READING ? LAST_READING : 383;
   int32 clocks       = ColumnCounter + (column - Column) * 259;

   if(DrawingCounter > 0)
   {
      /* The column in which the block ends, and the end of the one before: SBOUT's time counts from there. */
      const int32 whole   = DrawingCounter > ColumnCounter ? (DrawingCounter - ColumnCounter + 258) / 259 : 0;
      const int32 drawing = ColumnCounter + (whole > 1 ? whole - 1 : 0) * 259;
      if(drawing < clocks)
         clocks = drawing;
   }
   return clocks;
}

v810_timestamp_t VIP_Update(const v810_timestamp_t timestamp)
{
   int32 clocks = timestamp - last_ts;
   int32 running_timestamp = timestamp; /* late by the clocks since the last call, which games' timing is used to */

   while(clocks > 0)
   {
      int32 chunk_clocks = clocks;
      int32 quiet        = ClocksToNews() - 1;

      if(DrawingCounter > 0 && quiet >= DrawingCounter)
         quiet = DrawingCounter - 1;
      if(quiet > clocks)
         quiet = clocks;
      if(quiet > 0)
      {
         if(DrawingCounter > 0)
            DrawingCounter -= quiet;
         if(quiet < ColumnCounter)
            ColumnCounter -= quiet;
         else
         {
            Column       += (quiet - ColumnCounter) / 259 + 1;
            ColumnCounter = 259 - (quiet - ColumnCounter) % 259;
         }
         running_timestamp += quiet;
         clocks            -= quiet;
         continue;
      }

      if(DrawingCounter > 0 && chunk_clocks > DrawingCounter)
         chunk_clocks = DrawingCounter;
      if(chunk_clocks > ColumnCounter)
         chunk_clocks = ColumnCounter;

      running_timestamp += chunk_clocks;

      if(DrawingCounter > 0)
      {
         DrawingCounter -= chunk_clocks;
         if(DrawingCounter <= 0)
         {
            if(!KeepBlock())
               DrawBlock();
            SBOUT_InactiveTime = running_timestamp + 1120;
            SB_Latch = DrawingBlock;	/* Not exactly correct, but probably doesn't matter. */

            DrawingBlock++;
            if(DrawingBlock == 28)
            {
               DrawingActive = false;

               InterruptPending |= INT_XP_END;
               CheckIRQ();
            }
            else
               DrawingCounter += 1120 * 4;
         }
      }

      ColumnCounter -= chunk_clocks;
      if(ColumnCounter == 0)
      {
         /* The picture reads the table by itself. What is left of the last reading goes into saved states. */
         if(DisplayRegion == 3 && Column == LAST_READING)
         {
            const uint16 ctdata = VIP_MA16R16(DRAM, 0x1DFFE - (LAST_READING >> 2) * 2);

            if((ctdata >> 8) != Repeat)
            {
               Repeat = ctdata >> 8;
               RecalcBrightnessCache();
            }
         }

         ColumnCounter = 259;
         Column++;
         if(Column == 384)
         {
            Column = 0;

            if(DisplayActive)
            {
               if(DisplayRegion & 1)	/* Did we just finish displaying an active region? */
               {
                  if(DisplayRegion & 2)	/* finished displaying right eye */
                     InterruptPending |= INT_RFB_END;
                  else		/* Otherwise, left eye */
                     InterruptPending |= INT_LFB_END;

                  CheckIRQ();
               }
            }

            DisplayRegion = (DisplayRegion + 1) & 3;

            if(DisplayRegion == 0)	/* New frame start */
            {
               DisplayActive = DPCTRL & 0x2;

               if(DisplayActive)
               {
                  InterruptPending |= INT_FRAME_START;
                  CheckIRQ();
               }
               GameFrameCounter++;
               if(GameFrameCounter > FRMCYC) /* New game frame start? */
               {
                  InterruptPending |= INT_GAME_START;
                  CheckIRQ();

                  if(XPCTRL & XPCTRL_XP_EN)
                  {
                     StopDrawing();
                     DisplayFB      = DrawingFB;
                     DrawingFB     ^= 1;
                     DrawingBlock   = 0;
                     DrawingActive  = true;
                     DrawingCounter = 1120 * 4;
                  }

                  GameFrameCounter = 0;
               }

               ShowPicture();

               VB_ExitLoop();
            }
         }
      }

      clocks -= chunk_clocks;
   }

   last_ts = timestamp;

   return (timestamp + ClocksToNews());
}

int VIP_StateAction(StateMem *sm, int load, int data_only)
{
   SFORMAT StateRegs[] =
   {
      SFARRAY(FB[0][0], 0x6000 * 2 * 2),
      SFARRAY16(CHR_RAM, 0x8000 / sizeof(uint16)),
      SFARRAY16(DRAM, 0x20000 / sizeof(uint16)),

      SFVAR(InterruptPending),
      SFVAR(InterruptEnable),

      SFVAR(BRTA),
      SFVAR(BRTB),
      SFVAR(BRTC),
      SFVAR(REST),

      SFVAR(FRMCYC),
      SFVAR(DPCTRL),

      SFVARN_BOOL(DisplayActive, "DisplayActive"),

      SFVAR(XPCTRL),
      SFVAR(SBCMP),
      SFARRAY16(SPT, 4),
      SFARRAY16(GPLT, 4),	/* FIXME */
      SFARRAY16(JPLT, 4),

      SFVAR(BKCOL),

      SFVAR(Column),
      SFVAR(ColumnCounter),

      SFVAR(DisplayRegion),
      SFVARN_BOOL(DisplayFB, "DisplayFB"),

      SFVAR(GameFrameCounter),

      SFVAR(DrawingCounter),

      SFVARN_BOOL(DrawingActive, "DrawingActive"),
      SFVARN_BOOL(DrawingFB, "DrawingFB"),
      SFVAR(DrawingBlock),

      SFVAR(SB_Latch),
      SFVAR(SBOUT_InactiveTime),

      SFVAR(Repeat),
      SFEND
   };

   int ret = EcdState_Action(sm, load, data_only, StateRegs, "VIP", false);

   if(load)
   {
      int i;

      Changes[0]++;
      Changes[1]++;
      Source++;
      Kept = false;
      memset(DrawnFrom, 0, sizeof(DrawnFrom));

      Column %= 384;
      if(Column < 0)
         Column += 384;

      if(ColumnCounter < 1)
         ColumnCounter = 1;
      else if(ColumnCounter > 1000)
         ColumnCounter = 1000;

      /* DrawingBlock indexes the framebuffer via FB[..] + DrawingBlock * 2
       * and holds 0..27 while drawing; 28 when it is done. An out-of-range value from a savestate would move the
       * 384-pixel column store past the end of FB. SB_Latch shadows it and
       * is left-shifted by 8 when read back, so clamp it the same way. */
      if(DrawingBlock > 28 || (DrawingBlock == 28 && DrawingActive))
         DrawingBlock = 0;

      if(SB_Latch < 0 || SB_Latch >= 28)
         SB_Latch = 0;

      RecalcBrightnessCache();
      for(i = 0; i < 4; i++)
      {
         Recalc_GPLT_Cache(i);
         Recalc_JPLT_Cache(i);
      }
   }

   return(ret);
}
