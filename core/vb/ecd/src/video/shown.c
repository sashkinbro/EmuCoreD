/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "shown.h"

#include <arm_neon.h>
#include <string.h>

/* 16 columns of 16 bytes as 16 rows. */
static inline void Turn(const uint8_t *from, uint8_t *to)
{
   uint8x16_t a[16], b[16];
   int i;
   for(i = 0; i < 16; i++)
      a[i] = vld1q_u8(from + 64 * i);
#define ROUND(in, out) for(i = 0; i < 8; i++) { out[2 * i] = vzip1q_u8(in[i], in[i + 8]); out[2 * i + 1] = vzip2q_u8(in[i], in[i + 8]); }
   ROUND(a, b)
   ROUND(b, a)
   ROUND(a, b)
   ROUND(b, a)
#undef ROUND
   for(i = 0; i < 16; i++)
      vst1q_u8(to + 384 * i, a[i]);
}

void VIP_ByRows(const uint8_t *eye, uint8_t rows[64][384])
{
   int x, y;
   for(y = 0; y < 64; y += 16)
      for(x = 0; x < 384; x += 16)
         Turn(eye + 64 * x + y, &rows[y][x]);
}

/* count: a multiple of 4. row: a number below 16 for every pixel, `shift` bits up. */
static inline void Row(const uint8_t *numbers, const uint8x16x4_t *planes, const uint32_t *colours, uint32_t *to, int count)
{
   int x = 0;
   for(; x + 16 <= count; x += 16)
   {
      const uint8x16_t n = vld1q_u8(numbers + x);
      uint8x16x4_t px;
      px.val[0] = vqtbl1q_u8(planes->val[0], n);
      px.val[1] = vqtbl1q_u8(planes->val[1], n);
      px.val[2] = vqtbl1q_u8(planes->val[2], n);
      px.val[3] = vqtbl1q_u8(planes->val[3], n);
      vst4q_u8((uint8_t *)(to + x), px);
   }
   for(; x < count; x++)
      to[x] = colours[numbers[x]];
}

/* Neighbouring columns in the same colours. */
typedef struct { int from, count; uint8x16x4_t planes; const uint32_t *colours; } Stretch;

static int Stretches(const uint32_t *colours, int each, Stretch out[96])
{
   int g, n = 0;
   for(g = 0; g < 96; g++)
   {
      const uint32_t *mine = colours + g * each;
      if(n && !memcmp(mine, out[n - 1].colours, each * sizeof(uint32_t)))
      {
         out[n - 1].count += 4;
         continue;
      }
      uint32_t all[16];
      int i;
      for(i = 0; i < 16; i++)
         all[i] = mine[i % each];
      out[n].from    = g * 4;
      out[n].count   = 4;
      out[n].colours = mine;
      out[n].planes  = vld4q_u8((const uint8_t *)all);
      n++;
   }
   return n;
}

static void PaintRow(const uint8_t numbers[384], const Stretch *stretches, int n, uint32_t *to)
{
   int i;
   for(i = 0; i < n; i++)
      Row(numbers + stretches[i].from, &stretches[i].planes, stretches[i].colours, to + stretches[i].from, stretches[i].count);
}

void VIP_Paint(const uint8_t *eye, const uint32_t colours[96][4], uint32_t *to, int stride)
{
   uint8_t rows[64][384], numbers[384];
   Stretch stretches[96];
   const int n = Stretches(&colours[0][0], 4, stretches);
   int x, y;
   VIP_ByRows(eye, rows);
   for(y = 0; y < 224; y++)
   {
      const int8x16_t down = vdupq_n_s8((int8_t)(-2 * (y & 3)));
      for(x = 0; x < 384; x += 16)
         vst1q_u8(numbers + x, vandq_u8(vshlq_u8(vld1q_u8(&rows[y >> 2][x]), down), vdupq_n_u8(3)));
      PaintRow(numbers, stretches, n, to + (size_t)y * stride);
   }
}

void VIP_PaintBoth(const uint8_t *left, const uint8_t *right, const uint32_t colours[96][16], uint32_t *to, int stride)
{
   uint8_t rows[2][64][384], numbers[384];
   Stretch stretches[96];
   const int n = Stretches(&colours[0][0], 16, stretches);
   int x, y;
   VIP_ByRows(left, rows[0]);
   VIP_ByRows(right, rows[1]);
   for(y = 0; y < 224; y++)
   {
      const int8x16_t down = vdupq_n_s8((int8_t)(-2 * (y & 3)));
      for(x = 0; x < 384; x += 16)
      {
         const uint8x16_t l = vshlq_u8(vld1q_u8(&rows[0][y >> 2][x]), down), r = vshlq_u8(vld1q_u8(&rows[1][y >> 2][x]), down);
         vst1q_u8(numbers + x, vandq_u8(vbslq_u8(vdupq_n_u8(3), l, vshlq_n_u8(r, 2)), vdupq_n_u8(15)));
      }
      PaintRow(numbers, stretches, n, to + (size_t)y * stride);
   }
}
