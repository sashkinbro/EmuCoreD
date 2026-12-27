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

#include "../machine/vb.h"
#include "timer.h"

#include "../base/state_helpers.h"

#define TC_TENABLE	0x01
#define TC_ZSTAT	   0x02
#define TC_ZSTATCLR	0x04
#define TC_TIMZINT	0x08
#define TC_TCLKSEL	0x10

static uint8 TimerControl;
static uint16 TimerReloadValue;
static uint16 TimerCounter;
static int32 TimerDivider;
static v810_timestamp_t TimerLastTS;
static bool TimerStatus, TimerStatusShadow;
static bool ReloadPending;

/* Clocks until the timer runs out. Its counter can be caught up with whenever somebody looks. */
static int32 ClocksToZero(void)
{
   int32 ticks;
   if(TimerStatus)
   {
      if(TimerStatusShadow)
         return VB_EVENT_NONONO;
      return TimerDivider;
   }
   ticks = (!TimerCounter || ReloadPending) ? TimerReloadValue : TimerCounter;
   return TimerDivider + (ticks ? ticks - 1 : 0) * ((TimerControl & TC_TCLKSEL) ? 400 : 2000);
}

static void SetEvent(v810_timestamp_t timestamp)
{
   const int32 clocks = ClocksToZero();
   if(TimerControl & TC_TENABLE)
      VB_SetEvent(VB_EVENT_TIMER, clocks == VB_EVENT_NONONO ? clocks : timestamp + clocks);
}

v810_timestamp_t TIMER_NextTick(v810_timestamp_t timestamp)
{
   const int32 period = (TimerControl & TC_TCLKSEL) ? 400 : 2000;
   const int32 late   = timestamp - (TimerLastTS + TimerDivider);
   if(!(TimerControl & TC_TENABLE))
      return VB_EVENT_NONONO;
   return late < 0 ? timestamp - late : timestamp - late + (late / period + 1) * period;
}

v810_timestamp_t TIMER_Update(v810_timestamp_t timestamp)
{
   int32 run_time = timestamp - TimerLastTS;

   if(TimerControl & TC_TENABLE)
   {
      TimerDivider -= run_time;
      while(TimerDivider <= 0)
      {
         if(!TimerCounter || ReloadPending)
         {
            TimerCounter = TimerReloadValue;
            ReloadPending = false;
         }

         if(TimerCounter)
            TimerCounter--;

         if(!TimerCounter || TimerStatus)
         {
            TimerStatusShadow = TimerStatus = true;
         }

         VBIRQ_Assert(VBIRQ_SOURCE_TIMER, TimerStatusShadow && (TimerControl & TC_TIMZINT));
         TimerDivider += (TimerControl & TC_TCLKSEL) ? 400 : 2000;
      }
   }

   TimerLastTS = timestamp;

   run_time = (TimerControl & TC_TENABLE) ? ClocksToZero() : VB_EVENT_NONONO;
   return run_time == VB_EVENT_NONONO ? run_time : timestamp + run_time;
}

void TIMER_ResetTS(void)
{
   TimerLastTS = 0;
}

uint8 TIMER_Read(const v810_timestamp_t timestamp, uint32 A)
{
   TIMER_Update(timestamp);

   switch(A & 0xFF)
   {
      case 0x18:
         return TimerCounter;
      case 0x1C:
         return TimerCounter >> 8;
      case 0x20:
         return TimerControl | (0xE0 | TC_ZSTATCLR) | (TimerStatus ? TC_ZSTAT : 0);
   }

   return 0;
}

void TIMER_Write(const v810_timestamp_t timestamp, uint32 A, uint8 V)
{
   if(A & 0x3)
      return;

   TIMER_Update(timestamp);

   switch(A & 0xFF)
   {
      case 0x18:
         TimerReloadValue &= 0xFF00;
         TimerReloadValue |= V;
         ReloadPending = true;
         SetEvent(timestamp);
         break;

      case 0x1C:
         TimerReloadValue &= 0x00FF;
         TimerReloadValue |= V << 8;
         ReloadPending = true;
         SetEvent(timestamp);
         break;

      case 0x20:
         if(V & TC_ZSTATCLR)
         {
            /* Faulty Z-Stat-Clr */
            if((TimerControl & TC_TENABLE) && TimerCounter == 0) { }
            else
               TimerStatus = false;
            TimerStatusShadow = false;
         }
         if((V & TC_TENABLE) && !(TimerControl & TC_TENABLE))
            TimerDivider = (V & TC_TCLKSEL) ? 400 : 2000;
         TimerControl = V & (0x10 | 0x08 | 0x01);

         if(!(TimerControl & TC_TIMZINT))
            TimerStatus = TimerStatusShadow = false;

         VBIRQ_Assert(VBIRQ_SOURCE_TIMER, TimerStatusShadow && (TimerControl & TC_TIMZINT));

         SetEvent(timestamp);
         break;
   }
}

void TIMER_Power(void)
{
   TimerLastTS       = 0;

   TimerCounter      = 0xFFFF;
   TimerReloadValue  = 0xFFFF;
   TimerDivider      = 2000;

   TimerStatus       = false;
   TimerStatusShadow = false;
   TimerControl      = 0;

   ReloadPending     = false;

   VBIRQ_Assert(VBIRQ_SOURCE_TIMER, false);
}

int TIMER_StateAction(StateMem *sm, int load, int data_only)
{
   SFORMAT StateRegs[] =
   {
      SFVARN(TimerCounter, "TimerCounter"),
      SFVARN(TimerReloadValue, "TimerReloadValue"),
      SFVARN(TimerDivider, "TimerDivider"),
      SFVARN_BOOL(TimerStatus, "TimerStatus"),
      SFVARN_BOOL(TimerStatusShadow, "TimerStatusShadow"),
      SFVARN(TimerControl, "TimerControl"),
      SFVARN_BOOL(ReloadPending, "ReloadPending"),
      SFEND
   };

   return EcdState_Action(sm, load, data_only, StateRegs, "TIMER", false);
}
