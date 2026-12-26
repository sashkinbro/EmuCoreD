// SPDX-License-Identifier: GPL-3.0-or-later
// The V810's floating-point operations, done by the processor of an ARM64 device, whose status register reports the same
// IEEE exceptions. The operands are never NaN, infinity or subnormal: the V810 refuses those before it starts.
#pragma once

#include <cstdint>
#include <cstring>

#if !defined(__aarch64__)
#error "Only ARM64 is supported"
#endif

using float32 = uint32_t;

enum
{
   float_flag_inexact   = 1,
   float_flag_underflow = 2,
   float_flag_overflow  = 4,
   float_flag_divbyzero = 8,
   float_flag_invalid   = 16
};

inline int float_exception_flags;

namespace fpu
{
   enum : uint64_t { kInvalid = 1, kDivByZero = 2, kOverflow = 4, kUnderflow = 8, kInexact = 16 }; // FPSR

   inline float value(float32 bits) { float f; std::memcpy(&f, &bits, 4); return f; }
   inline float32 bits(float f) { float32 b; std::memcpy(&b, &f, 4); return b; }

   inline void raise(uint64_t fpsr)
   {
      float_exception_flags |= ((fpsr & kInexact) ? float_flag_inexact : 0) | ((fpsr & kUnderflow) ? float_flag_underflow : 0) |
                               ((fpsr & kOverflow) ? float_flag_overflow : 0) | ((fpsr & kDivByZero) ? float_flag_divbyzero : 0) |
                               ((fpsr & kInvalid) ? float_flag_invalid : 0);
   }

   // An operation again, in double precision and scaled by a power of two, so it neither overflows nor underflows.
   // Rounding twice gives the same as once: a double has more than twice the bits of a float.
   template <typename Op> float scaled(Op op, float a, float b, double scale, uint64_t &fpsr)
   {
      double x = a, y = b, d;
      float f;
      asm volatile("msr fpsr, xzr" : "+w"(x), "+w"(y)::"memory"); // (the operands go through, so it comes first)
      d = op(x, y) * scale;
      asm volatile("fcvt %s0, %d1\n\tmrs %2, fpsr" : "=w"(f), "+w"(d), "=r"(fpsr)::"memory");
      return f;
   }

   template <typename Op> float32 finish(float result, uint64_t fpsr, Op op, float a, float b)
   {
      if (__builtin_expect((fpsr & (kInvalid | kDivByZero | kOverflow | kUnderflow)) != 0, 0))
      {
         if (fpsr & kOverflow)
         {
            // The V810 stores the result with its exponent wrapped by 192.
            uint64_t again = 0;
            result = scaled(op, a, b, 0x1p-192, again);
            fpsr   = kOverflow | (again & kInexact);
         }
         else if ((fpsr & kUnderflow) && (bits(result) & 0x7FFFFFFF) == 0x00800000)
         {
            // ARM looks for a tiny result before rounding, the V810 after it.
            uint64_t again = 0;
            const float unlimited = scaled(op, a, b, 0x1p+64, again);
            if ((bits(unlimited) & 0x7FFFFFFF) >= 0x20800000) // 2^-62
               fpsr &= ~kUnderflow;
         }
      }
      raise(fpsr);
      return bits(result);
   }
}

#define VB_FPU_OPERATION(name, instruction, expression)                                                 \
   inline float32 name(float32 a, float32 b)                                                            \
   {                                                                                                    \
      const float x = fpu::value(a), y = fpu::value(b);                                                 \
      float r;                                                                                          \
      uint64_t fpsr;                                                                                    \
      asm volatile("msr fpsr, xzr\n\t" instruction " %s0, %s2, %s3\n\tmrs %1, fpsr"                     \
                   : "=&w"(r), "=r"(fpsr) : "w"(x), "w"(y) : "memory");                                 \
      return fpu::finish(r, fpsr, [](double p, double q) { return expression; }, x, y);                 \
   }

VB_FPU_OPERATION(float32_add, "fadd", p + q)
VB_FPU_OPERATION(float32_sub, "fsub", p - q)
VB_FPU_OPERATION(float32_mul, "fmul", p * q)
VB_FPU_OPERATION(float32_div, "fdiv", p / q)
#undef VB_FPU_OPERATION

inline float32 int32_to_float32(int32_t a)
{
   float r;
   uint64_t fpsr;
   asm volatile("msr fpsr, xzr\n\tscvtf %s0, %w2\n\tmrs %1, fpsr" : "=&w"(r), "=r"(fpsr) : "r"(a) : "memory");
   fpu::raise(fpsr);
   return fpu::bits(r);
}

// To the nearest integer, halves to the even one.
inline int32_t float32_to_int32(float32 a)
{
   int32_t r;
   uint64_t fpsr;
   asm volatile("msr fpsr, xzr\n\tfcvtns %w0, %s2\n\tmrs %1, fpsr" : "=&r"(r), "=r"(fpsr) : "w"(fpu::value(a)) : "memory");
   fpu::raise(fpsr);
   return r;
}

inline int32_t float32_to_int32_round_to_zero(float32 a)
{
   int32_t r;
   uint64_t fpsr;
   asm volatile("msr fpsr, xzr\n\tfcvtzs %w0, %s2\n\tmrs %1, fpsr" : "=&r"(r), "=r"(fpsr) : "w"(fpu::value(a)) : "memory");
   fpu::raise(fpsr);
   return r;
}

inline bool float32_eq(float32 a, float32 b) { return fpu::value(a) == fpu::value(b); }
inline bool float32_lt(float32 a, float32 b) { return fpu::value(a) < fpu::value(b); }
