/* V810 Emulator
 *
 * Copyright (C) 2006 David Tucker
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

/* Changed for EmuCoreD: behind the interface of cpu.h; the slower mode that emulates the pipeline and the instruction
 * cache is gone, and so are 32-bit buses and separate I/O handlers, which this console does not have. */

#include <string.h>
#include <algorithm>

#include "../base/masmem.h"
#include "../base/math_ops.h"
#include "../base/state_helpers.h"

#include "v810_opt.h"
#include "v810_cpu.h"

/* Plain memory without a call. */
#define FAST_REGION(A) Bus.region[((A) >> 24) & 7]
#define FAST_RD8(A) (FAST_REGION(A).base ? FAST_REGION(A).base[(A) & FAST_REGION(A).mask] : Bus.read8(timestamp, (A)))
#define FAST_RD16(A) (FAST_REGION(A).base ? LoadU16_LE((uint16 *)&FAST_REGION(A).base[(A) & FAST_REGION(A).mask]) : Bus.read16(timestamp, (A)))
#define FAST_RD32(A) (FAST_REGION(A).base ? LoadU32_LE((uint32 *)&FAST_REGION(A).base[(A) & FAST_REGION(A).mask]) : ReadHalves(Bus, timestamp, (A)))
#define FAST_WR8(A, V) do { const uint32 fa_ = (A); if(FAST_REGION(fa_).writable) { FAST_REGION(fa_).base[fa_ & FAST_REGION(fa_).mask] = (V); Stored(fa_); } else Bus.write8(timestamp, fa_, (V)); } while(0)
#define FAST_WR16(A, V) do { const uint32 fa_ = (A); if(FAST_REGION(fa_).writable) { StoreU16_LE((uint16 *)&FAST_REGION(fa_).base[fa_ & FAST_REGION(fa_).mask], (V)); Stored(fa_); } else Bus.write16(timestamp, fa_, (V)); } while(0)
#define FAST_WR32(A, V) do { const uint32 fa_ = (A); const uint32 fv_ = (V); if(FAST_REGION(fa_).writable) { StoreU32_LE((uint32 *)&FAST_REGION(fa_).base[fa_ & FAST_REGION(fa_).mask], fv_); Stored(fa_); } else { Bus.write16(timestamp, fa_, fv_ & 0xFFFF); Bus.write16(timestamp, fa_ | 2, fv_ >> 16); } } while(0)

static INLINE uint32 ReadHalves(const vb::CpuBus &bus, v810_timestamp_t &timestamp, uint32 A)
{
   const uint32 low = bus.read16(timestamp, A);
   return low | ((uint32)bus.read16(timestamp, A | 2) << 16);
}

static void WriteTrampoline(uint8 *end)
{
   for(unsigned int i = 0; i < V810_FAST_MAP_TRAMPOLINE_SIZE; i += 2)
   {
      end[i + 0] = 0;
      end[i + 1] = 0x36 << 2;
   }
}

V810::V810(const vb::CpuBus &bus) : Bus(bus)
{
   memset(DummyRegion, 0, V810_FAST_MAP_PSIZE);
   WriteTrampoline(DummyRegion + V810_FAST_MAP_PSIZE);

   for(const auto &region : Bus.region)
      if(region.base)
         WriteTrampoline(region.base + region.mask + 1);

   for(uint64 A = 0; A < (1ULL << 32); A += V810_FAST_MAP_PSIZE)
   {
      const auto &region = Bus.region[(A >> 24) & 7];
      FastMap[A / V810_FAST_MAP_PSIZE] = region.base ? region.base - (A & ~(uint64)region.mask) : DummyRegion - A;
   }

   in_bstr_to = 0; /* saved in states, so never left uninitialized */
   Running    = false;
   reset();
}

std::unique_ptr<vb::Cpu> vb::createInterpreter(const CpuBus &bus)
{
   return std::make_unique<V810>(bus);
}

INLINE void V810::RecalcIPendingCache(void)
{
   IPendingCache = 0;

   /* Of course don't generate an interrupt if there's not one pending! */
   if(ilevel < 0)
      return;

   /* If CPU is halted because of a fatal exception, don't let an interrupt
    * take us out of this halted status. */
   if(Halted == HALT_FATAL_EXCEPTION)
      return;

   /* If the NMI pending, exception pending, and/or interrupt disabled bit
    * is set, don't accept any interrupts. */
   if(S_REG[PSW] & (PSW_NP | PSW_EP | PSW_ID))
      return;

   /* If the interrupt level is lower than the interrupt enable level, don't
    * accept it. */
   if(ilevel < (int)((S_REG[PSW] & PSW_IA) >> 16))
      return;

   IPendingCache = 0xFF;
}

/* TODO: "An interrupt that occurs during restore/dump/clear operation is internally held and is accepted after the
 * operation in progress is finished. The maskable interrupt is held internally only when the EP, NP, and ID flags
 * of PSW are all 0."
 *
 * This behavior probably doesn't have any relevance on the PC-FX, unless we're sadistic
 * and try to restore cache from an interrupt acknowledge register or dump it to a register
 * controlling interrupt masks...  I wanna be sadistic~
 */

void V810::CacheClear(uint32 start, uint32 count)
{
   for(uint32 i = 0; i < count && (i + start) < 128; i++)
      memset(&Cache[i + start], 0, sizeof(V810_CacheEntry_t));
}

INLINE void V810::StoreWord(v810_timestamp_t &timestamp, uint32 A, uint32 V)
{
   timestamp += 2;
   FAST_WR16(A, V & 0xFFFF);

   timestamp += 2;
   FAST_WR16(A | 2, V >> 16);
}

INLINE uint32 V810::LoadWord(v810_timestamp_t &timestamp, uint32 A)
{
   uint32 ret;

   timestamp += 2;
   ret        = FAST_RD16(A);

   timestamp += 2;
   ret       |= (uint32)FAST_RD16(A | 2) << 16;
   return ret;
}

void V810::CacheDump(v810_timestamp_t &timestamp, const uint32 SA)
{
   int i;
   for(i = 0; i < 128; i++)
   {
      StoreWord(timestamp, SA + i * 8 + 0, Cache[i].data[0]);
      StoreWord(timestamp, SA + i * 8 + 4, Cache[i].data[1]);
   }

   for(i = 0; i < 128; i++)
   {
      uint32 icht = Cache[i].tag | ((int)Cache[i].data_valid[0] << 22) | ((int)Cache[i].data_valid[1] << 23);

      StoreWord(timestamp, SA + 1024 + i * 4, icht);
   }
}

void V810::CacheRestore(v810_timestamp_t &timestamp, const uint32 SA)
{
   int i;
   for(i = 0; i < 128; i++)
   {
      Cache[i].data[0] = LoadWord(timestamp, SA + i * 8 + 0);
      Cache[i].data[1] = LoadWord(timestamp, SA + i * 8 + 4);
   }

   for(i = 0; i < 128; i++)
   {
      uint32 icht            = LoadWord(timestamp, SA + 1024 + i * 4);

      Cache[i].tag           = icht & ((1 << 22) - 1);
      Cache[i].data_valid[0] = (icht >> 22) & 1;
      Cache[i].data_valid[1] = (icht >> 23) & 1;
   }
}

/* Reinitialize the defaults in the CPU */
void V810::reset()
{
   memset(P_REG, 0, sizeof(P_REG));
   memset(S_REG, 0, sizeof(S_REG));
   memset(Cache, 0, sizeof(Cache));

   P_REG[0]      =  0x00000000;
   SetPC(0xFFFFFFF0);

   S_REG[ECR]    =  0x0000FFF0;
   S_REG[PSW]    =  0x00008000;

   S_REG[PIR]    =  0x00005346;

   S_REG[TKCW]   =  0x000000E0;
   Halted = HALT_NONE;
   ilevel = -1;

   lastop = 0;

   in_bstr = false;
   have_src_cache = false;
   have_dst_cache = false;
   src_cache = 0;
   dst_cache = 0;

   RecalcIPendingCache();
}

void V810::setInterrupt(int level)
{
   ilevel = level;
   RecalcIPendingCache();
}

void V810::setRegister(unsigned which, uint32 value)
{
   if(which & 31)
      P_REG[which & 31] = value;
}

INLINE void V810::SetFlag(uint32 n, bool condition)
{
   S_REG[PSW] &= ~n;

   if(condition)
      S_REG[PSW] |= n;
}

INLINE void V810::SetSZ(uint32 value)
{
   SetFlag(PSW_Z, !value);
   SetFlag(PSW_S, value & 0x80000000);
}

#define SetPREG(n, val) { P_REG[n] = val; }

INLINE void V810::SetSREG(v810_timestamp_t &timestamp, unsigned int which, uint32 value)
{
   switch(which)
   {
      case ECR:      /* Read-only */
      case PIR:      /* Read-only (obviously) */
      case TKCW:     /* Read-only */
         break;

      case EIPSW:
      case FEPSW:
         S_REG[which] = value & 0xFF3FF;
         break;

      case PSW:
         S_REG[which] = value & 0xFF3FF;
         RecalcIPendingCache();
         break;

      case EIPC:
      case FEPC:
         S_REG[which] = value & 0xFFFFFFFE;
         break;

      case ADDTRE:
         S_REG[ADDTRE] = value & 0xFFFFFFFE;
         break;

      case CHCW:
         S_REG[CHCW] = value & 0x2;

         switch(value & 0x31)
         {
            case 0x00:
               break;
            case 0x01:
               CacheClear((value >> 20) & 0xFFF, (value >> 8) & 0xFFF);
               break;
            case 0x10:
               CacheDump(timestamp, value & ~0xFF);
               break;
            case 0x20:
               CacheRestore(timestamp, value & ~0xFF);
               break;
         }
         break;
   }
}

void V810::SetPC(uint32 new_pc)
{
   PC_ptr = &FastMap[new_pc >> V810_FAST_MAP_SHIFT][new_pc];
   PC_base = PC_ptr - new_pc;
}

#define RB_GETPC()      	((uint32)(PC_ptr - PC_base))
#define RB_SETPC(new_pc_raw)	SetPC(new_pc_raw)
#define RB_PCRELCHANGE(delta)	SetPC(RB_GETPC() + (delta))
#define RB_INCPCBY2()		{ PC_ptr += 2; }
#define RB_INCPCBY4()		{ PC_ptr += 4; }
#define RB_DECPCBY2()		{ PC_ptr -= 2; }
#define RB_RDOP(PC_offset, ...)	LoadU16_LE((uint16 *)&PC_ptr[PC_offset])

void V810::run(EventHandler events)
{
   Running = true;
   while(Running)
   {
      if(!IPendingCache && Halted)
         clock = nextEvent;
      else
         interpret(INT32_MAX);
      nextEvent = events(clock);
   }
}

void V810::interpret(int32 steps)
{
 #include "v810_oploop.inc"
}

#define BSTR_OP_MOV dst_cache &= ~(1 << dstoff); dst_cache |= ((src_cache >> srcoff) & 1) << dstoff;
#define BSTR_OP_NOT dst_cache &= ~(1 << dstoff); dst_cache |= (((src_cache >> srcoff) & 1) ^ 1) << dstoff;

#define BSTR_OP_XOR dst_cache ^=    ((src_cache >> srcoff) & 1)      << dstoff;
#define BSTR_OP_OR  dst_cache |=    ((src_cache >> srcoff) & 1)      << dstoff;
#define BSTR_OP_AND dst_cache &= ~((((src_cache >> srcoff) & 1) ^ 1) << dstoff);

#define BSTR_OP_XORN dst_cache  ^= (((src_cache >> srcoff) & 1) ^ 1) << dstoff;
#define BSTR_OP_ORN  dst_cache |=  (((src_cache >> srcoff) & 1) ^ 1) << dstoff;
#define BSTR_OP_ANDN dst_cache &= ~(((src_cache >> srcoff) & 1)      << dstoff);

#define DO_BSTR(op) { 						\
                while(len)					\
                {						\
                 if(!have_src_cache)                            \
                 {                                              \
		  have_src_cache = true;			\
                  src_cache = LoadWord(timestamp, src);       \
                 }                                              \
								\
		 if(!have_dst_cache)				\
		 {						\
		  have_dst_cache = true;			\
                  dst_cache = LoadWord(timestamp, dst);       \
                 }                                              \
								\
		 op;						\
                 srcoff = (srcoff + 1) & 0x1F;			\
                 dstoff = (dstoff + 1) & 0x1F;			\
		 len--;						\
								\
		 if(!srcoff)					\
		 {                                              \
		  src += 4;					\
		  have_src_cache = false;			\
		 }                                              \
								\
                 if(!dstoff)                                    \
                 {                                              \
                  StoreWord(timestamp, dst, dst_cache);        \
                  dst += 4;                                     \
                  have_dst_cache = false;			\
                  if(timestamp >= nextEvent)		\
                    break;					\
                 }                                              \
                }						\
                if(have_dst_cache)				\
                 StoreWord(timestamp, dst, dst_cache);		\
		}

INLINE bool V810::Do_BSTR_Search(v810_timestamp_t &timestamp, const int inc_mul, unsigned int bit_test)
{
   uint32 srcoff       = (P_REG[27] & 0x1F);
   uint32 len          = P_REG[28];
   uint32 bits_skipped = P_REG[29];
   uint32 src          = (P_REG[30] & 0xFFFFFFFC);
   bool found          = false;

   while (len)
   {
      if (!have_src_cache)
      {
         have_src_cache = true;
         timestamp++;
         src_cache = LoadWord(timestamp, src);
      }

      if(((src_cache >> srcoff) & 1) == bit_test)
      {
         found = true;

         /* Fix the bit offset and word address to "1 bit before" it was found */
         srcoff -= inc_mul * 1;
         if(srcoff & 0x20)		/* Handles 0x1F->0x20(0x00) and 0x00->0xFFFF... */
         {
            src -= inc_mul * 4;
            srcoff &= 0x1F;
         }
         break;
      }
      srcoff = (srcoff + inc_mul * 1) & 0x1F;
      bits_skipped++;
      len--;

      if(!srcoff)
      {
         have_src_cache = false;
         src += inc_mul * 4;
         if(timestamp >= nextEvent)
            break;
      }
   }

   P_REG[27] = srcoff;
   P_REG[28] = len;
   P_REG[29] = bits_skipped;
   P_REG[30] = src;


   if(found)               /* Set Z flag to 0 if the bit was found */
      SetFlag(PSW_Z, 0);
   else if(!len)           /* ...and if the search is over, and the bit was not
found, set it to 1 */
      SetFlag(PSW_Z, 1);

   if(found)               /* Bit found, so don't continue the search. */
      return false;

   return (bool)len;      /* Continue the search if any bits are left to search.
*/
}

bool V810::bstr_subop(v810_timestamp_t &timestamp, int sub_op, int arg1)
{
   if((sub_op >= 0x10) || (!(sub_op & 0x8) && sub_op >= 0x4))
   {
      SetPC(GetPC() - 2);
      Exception(INVALID_OP_HANDLER_ADDR, ECODE_INVALID_OP);

      return(false);
   }

   if(sub_op & 0x08)
   {
      uint32 dstoff = (P_REG[26] & 0x1F      );
      uint32 srcoff = (P_REG[27] & 0x1F      );
      uint32 len    = (P_REG[28]             );
      uint32 dst    = (P_REG[29] & 0xFFFFFFFC);
      uint32 src    = (P_REG[30] & 0xFFFFFFFC);

      switch(sub_op)
      {
         case ORBSU:
            DO_BSTR(BSTR_OP_OR);
            break;

         case ANDBSU:
            DO_BSTR(BSTR_OP_AND);
            break;

         case XORBSU:
            DO_BSTR(BSTR_OP_XOR);
            break;

         case MOVBSU:
            DO_BSTR(BSTR_OP_MOV);
            break;

         case ORNBSU:
            DO_BSTR(BSTR_OP_ORN);
            break;

         case ANDNBSU:
            DO_BSTR(BSTR_OP_ANDN);
            break;

         case XORNBSU:
            DO_BSTR(BSTR_OP_XORN);
            break;

         case NOTBSU:
            DO_BSTR(BSTR_OP_NOT);
            break;
      }

      P_REG[26] = dstoff;
      P_REG[27] = srcoff;
      P_REG[28] = len;
      P_REG[29] = dst;
      P_REG[30] = src;

      return (bool)P_REG[28];
   }

   return Do_BSTR_Search(timestamp, ((sub_op & 1) ? -1 : 1), (sub_op & 0x2) >> 1);
}

INLINE void V810::SetFPUOPNonFPUFlags(uint32 result)
{
   /* Now, handle flag setting */
   SetFlag(PSW_OV, 0);

   if(!(result & 0x7FFFFFFF)) /* Check to see if exponent and mantissa are 0 */
   {
      /* If Z flag is set, S and CY should be clear, even if it's negative
       * 0 (confirmed on real thing with subf.s, at least). */
      SetFlag(PSW_Z, 1);
      SetFlag(PSW_S, 0);
      SetFlag(PSW_CY, 0);
   }
   else
   {
      SetFlag(PSW_Z, 0);
      SetFlag(PSW_S, result & 0x80000000);
      SetFlag(PSW_CY, result & 0x80000000);
   }
}

INLINE bool V810::CheckFPInputException(uint32 fpval)
{
   /* Zero isn't a subnormal! (or is it) */
   if ((fpval & 0x7FFFFFFF))
   {
      switch ((fpval >> 23) & 0xFF)
      {
         case 0x00: /* Subnormal		   */
         case 0xFF: /* NaN or infinity */
            S_REG[PSW] |= PSW_FRO;

            SetPC(GetPC() - 4);
            Exception(FPU_HANDLER_ADDR, ECODE_FRO);
            return true;	/* Yes, exception occurred */
      }
   }
   return false;	/* No, no exception occurred. */
}

bool V810::FPU_DoesExceptionKillResult(void)
{
   if(float_exception_flags & float_flag_invalid)
      return true;
   if(float_exception_flags & float_flag_divbyzero)
      return true;
   return false;
}

void V810::FPU_DoException(void)
{
   if(float_exception_flags & float_flag_invalid)
   {
      S_REG[PSW] |= PSW_FIV;

      SetPC(GetPC() - 4);
      Exception(FPU_HANDLER_ADDR, ECODE_FIV);

      return;
   }

   if(float_exception_flags & float_flag_divbyzero)
   {
      S_REG[PSW] |= PSW_FZD;

      SetPC(GetPC() - 4);
      Exception(FPU_HANDLER_ADDR, ECODE_FZD);

      return;
   }

   if(float_exception_flags & float_flag_underflow)
      S_REG[PSW] |= PSW_FUD;

   if(float_exception_flags & float_flag_inexact)
      S_REG[PSW] |= PSW_FPR;

   /* FPR can be set along with overflow, so put the overflow exception handling
 * at the end here(for Exception() messes with PSW). */
   if(float_exception_flags & float_flag_overflow)
   {
      S_REG[PSW] |= PSW_FOV;

      SetPC(GetPC() - 4);
      Exception(FPU_HANDLER_ADDR, ECODE_FOV);
   }
}

bool V810::IsSubnormal(uint32 fpval)
{
   if( ((fpval >> 23) & 0xFF) == 0 && (fpval & ((1 << 23) - 1)) )
      return true;
   return false;
}

INLINE void V810::FPU_Math_Template(float32 (*func)(float32, float32), uint32 arg1, uint32 arg2)
{
   if(CheckFPInputException(P_REG[arg1]) || CheckFPInputException(P_REG[arg2]))
      return;
   {
      uint32 result;

      float_exception_flags = 0;
      result = func(P_REG[arg1], P_REG[arg2]);

      if(IsSubnormal(result))
      {
         float_exception_flags |= float_flag_underflow;
         float_exception_flags |= float_flag_inexact;
      }

      if(!FPU_DoesExceptionKillResult())
      {
         /* Force it to +/- zero before setting S/Z based off of it(confirmed
          * with subf.s on real V810, at least). */
         if(float_exception_flags & float_flag_underflow)
            result &= 0x80000000;

         SetFPUOPNonFPUFlags(result);
         SetPREG(arg1, result);
      }
      FPU_DoException();
   }
}

void V810::fpu_subop(v810_timestamp_t &timestamp, int sub_op, int arg1, int arg2)
{
   switch(sub_op)
   {
      case XB:
         timestamp++;	/* Unknown */
         P_REG[arg1] = (P_REG[arg1] & 0xFFFF0000) | ((P_REG[arg1] & 0xFF) << 8) | ((P_REG[arg1] & 0xFF00) >> 8);
         return;
      case XH:
         timestamp++;	/* Unknown */
         P_REG[arg1] = (P_REG[arg1] << 16) | (P_REG[arg1] >> 16);
         return;
         /* Does REV use arg1 or arg2 for the source register? */
      case REV:
         timestamp++;	/* Unknown */
         {
            /* Public-domain code snippet from:
             * http://graphics.stanford.edu/~seander/bithacks.html#ReverseParallel */
            uint32 v = P_REG[arg2]; /* 32-bit word to reverse bit order */

            /* swap odd and even bits */
            v = ((v >> 1) & 0x55555555) | ((v & 0x55555555) << 1);
            /* swap consecutive pairs */
            v = ((v >> 2) & 0x33333333) | ((v & 0x33333333) << 2);
            /* swap nibbles ...  */
            v = ((v >> 4) & 0x0F0F0F0F) | ((v & 0x0F0F0F0F) << 4);
            /* swap bytes */
            v = ((v >> 8) & 0x00FF00FF) | ((v & 0x00FF00FF) << 8);
            /* swap 2-byte long pairs */
            v = ( v >> 16             ) | ( v               << 16);

            P_REG[arg1] = v;
         }
         return;
      case MPYHW:
         timestamp += 9 - 1;	/* Unknown? */
         {
            /* interpret multiplier as 17-bit two's complement signed integer */
            uint32 v = P_REG[arg2] & ((1<<17) - 1);
            v -= (v & (1<<16)) << 1;
            P_REG[arg1] *= v;
         }
         return;
   }

   switch(sub_op)
   {
      default:
         SetPC(GetPC() - 4);
         Exception(INVALID_OP_HANDLER_ADDR, ECODE_INVALID_OP);
         break;

      case CVT_WS:
         timestamp += 5;
         {
            uint32 result;

            float_exception_flags = 0;
            result = int32_to_float32((int32)P_REG[arg2]);

            if(!FPU_DoesExceptionKillResult())
            {
               SetPREG(arg1, result);
               SetFPUOPNonFPUFlags(result);
            }
            FPU_DoException();
         }
         break;	/* End CVT.WS */

      case CVT_SW:
         timestamp += 8;
         if(CheckFPInputException(P_REG[arg2])) { }
         else
         {
            int32 result;

            float_exception_flags = 0;
            result = float32_to_int32(P_REG[arg2]);

            if(!FPU_DoesExceptionKillResult())
            {
               SetPREG(arg1, result);
               SetFlag(PSW_OV, 0);
               SetSZ(result);
            }
            FPU_DoException();
         }
         break;	/* End CVT.SW */

      case ADDF_S:
         timestamp += 8;
         FPU_Math_Template(float32_add, arg1, arg2);
         break;
      case SUBF_S:
         timestamp += 11;
         FPU_Math_Template(float32_sub, arg1, arg2);
         break;
      case CMPF_S:
         timestamp += 6;
         /* Don't handle this like subf.s because the flags
          * have slightly different semantics(mostly regarding
          * underflow/subnormal results) (confirmed on real V810). */
         if(CheckFPInputException(P_REG[arg1]) || CheckFPInputException(P_REG[arg2]))
         {

         }
         else
         {
            SetFlag(PSW_OV, 0);

            if(float32_eq(P_REG[arg1], P_REG[arg2]))
            {
               SetFlag(PSW_Z, 1);
               SetFlag(PSW_S, 0);
               SetFlag(PSW_CY, 0);
            }
            else
            {
               SetFlag(PSW_Z, 0);

               if(float32_lt(P_REG[arg1], P_REG[arg2]))
               {
                  SetFlag(PSW_S, 1);
                  SetFlag(PSW_CY, 1);
               }
               else
               {
                  SetFlag(PSW_S, 0);
                  SetFlag(PSW_CY, 0);
               }
            }
         }	/* else of if(CheckFP... */
         break;

      case MULF_S:
         timestamp += 7;
         FPU_Math_Template(float32_mul, arg1, arg2);
         break;

      case DIVF_S:
         timestamp += 43;
         FPU_Math_Template(float32_div, arg1, arg2);
         break;

      case TRNC_SW:
         timestamp += 7;

         if(CheckFPInputException(P_REG[arg2]))
         {

         }
         else
         {
            int32 result;

            float_exception_flags = 0;
            result = float32_to_int32_round_to_zero(P_REG[arg2]);

            if(!FPU_DoesExceptionKillResult())
            {
               SetPREG(arg1, result);
               SetFlag(PSW_OV, 0);
               SetSZ(result);
            }
            FPU_DoException();
         }
         break;	/* end TRNC.SW */
   }
}

/* Generate exception */
void V810::Exception(uint32 handler, uint16 eCode)
{
   /* Exception overhead is unknown. */

   /* Invalidate our bitstring state(forces the instruction to be re-read, and
    * the r/w buffers reloaded). */
   in_bstr        = false;
   have_src_cache = false;
   have_dst_cache = false;

   if(S_REG[PSW] & PSW_NP)        /* Fatal exception */
   {
      Halted        = HALT_FATAL_EXCEPTION;
      IPendingCache = 0;
   }
   else if(S_REG[PSW] & PSW_EP)  /* Double Exception */
   {
      S_REG[FEPC]  = GetPC();
      S_REG[FEPSW] = S_REG[PSW];

      S_REG[ECR]   = (S_REG[ECR] & 0xFFFF) | (eCode << 16);
      S_REG[PSW]  |= PSW_NP;
      S_REG[PSW]  |= PSW_ID;
      S_REG[PSW]  &= ~PSW_AE;

      SetPC(0xFFFFFFD0);
      IPendingCache = 0;
   }
   else 	                        /* Regular exception */
   {
      S_REG[EIPC]  = GetPC();
      S_REG[EIPSW] = S_REG[PSW];
      S_REG[ECR]   = (S_REG[ECR] & 0xFFFF0000) | eCode;
      S_REG[PSW]  |= PSW_EP;
      S_REG[PSW]  |= PSW_ID;
      S_REG[PSW]  &= ~PSW_AE;

      SetPC(handler);
      IPendingCache = 0;
   }
}

int V810::stateAction(StateMem *sm, int load, int data_only)
{
   int ret;
   int32 next_event_ts_delta;
   uint32 PC_tmp               = GetPC();

   P_REG[0] = 0; /* What was written to it is gone before anybody reads it. */

   uint32 cache_tag[128], cache_data[128 * 2];
   bool cache_data_valid[128 * 2];

   next_event_ts_delta = nextEvent - clock;
   for(int i = 0; i < 128; i++)
   {
      cache_tag[i] = Cache[i].tag;
      for(int half = 0; half < 2; half++)
      {
         cache_data[i * 2 + half]       = Cache[i].data[half];
         cache_data_valid[i * 2 + half] = Cache[i].data_valid[half];
      }
   }

   SFORMAT StateRegs[] =
   {
      SFARRAY32(P_REG, 32),
      SFARRAY32(S_REG, 32),
      SFVARN(PC_tmp, "PC"),
      SFVARN(Halted, "Halted"),

      SFVARN(lastop, "lastop"),

      SFARRAY32(cache_tag, 128),
      SFARRAY32(cache_data, 128 * 2),
      SFARRAYB(cache_data_valid, 128 * 2),

      SFVARN(ilevel, "ilevel"),		/* Perhaps remove in future? */
      SFVARN(next_event_ts_delta, "next_event_ts_delta"),

      /* Bitstring stuff: */
      SFVARN(src_cache, "src_cache"),
      SFVARN(dst_cache, "dst_cache"),
      SFVARN_BOOL(have_src_cache, "have_src_cache"),
      SFVARN_BOOL(have_dst_cache, "have_dst_cache"),
      SFVARN_BOOL(in_bstr, "in_bstr"),
      SFVARN(in_bstr_to, "in_bstr_to"),

      SFEND
   };

   ret = EcdState_Action(sm, load, data_only, StateRegs, "V810", false);

   if(load)
   {
      /* std::max is sanity check for a corrupted save state to not crash emulation,
       * std::min<int64>(0x7FF... is a sanity check and for the case where nextEvent is set to an extremely large value to
       * denote that it's not happening anytime soon, which could cause an overflow if our current timestamp is larger
       * than what it was when the state was saved.
       */
      nextEvent = std::max<int64>(clock, std::min<int64>(0x7FFFFFFF, (int64)clock + next_event_ts_delta));

      RecalcIPendingCache();

      /* Instructions always begin on a 16-bit boundary, and the hardware
       * forces the low bit of PC clear. Every runtime path that sets PC
       * already masks it, so only a corrupt savestate can introduce an odd
       * PC, which would make the instruction fetch issue a misaligned 16-bit
       * load (undefined behavior, and a fault on strict-alignment targets). */
      SetPC(PC_tmp & ~(uint32)1);
      for(int i = 0; i < 128; i++)
      {
         Cache[i].tag = cache_tag[i];
         for(int half = 0; half < 2; half++)
         {
            Cache[i].data[half]       = cache_data[i * 2 + half];
            Cache[i].data_valid[half] = cache_data_valid[i * 2 + half];
         }
      }
   }

   return ret;
}
