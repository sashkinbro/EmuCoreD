/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What both eyes see. */
#ifndef VB_SHOWN_H
#define VB_SHOWN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
   /* Another one for every other picture, never 0. The same one: every pixel is as before. */
   uint64_t number;
   /* The left and the right eye: 2 bits per pixel, the upper one low; 64 bytes per column. As long as the console stands still. */
   const uint8_t *eyes[2];
   /* For every 4 columns what the four shades are: B, G, R of the brightness, then bits 0-1 the shade and 2-7 the level
    * of the brightest shade / 4. */
   uint32_t shades[2][96][4];
} VIP_Shown;

const VIP_Shown *VIP_WhatIsShown(void);

/* One eye in the given colours, `stride` pixels from row to row. */
void VIP_Paint(const uint8_t *eye, const uint32_t colours[96][4], uint32_t *to, int stride);
/* Both eyes in one picture; the colours by the shade of the left eye + 4 x that of the right one. */
void VIP_PaintBoth(const uint8_t *left, const uint8_t *right, const uint32_t colours[96][16], uint32_t *to, int stride);
/* An eye by rows: 4 rows of pixels in one of 384 bytes, as they are in the columns. */
void VIP_ByRows(const uint8_t *eye, uint8_t rows[64][384]);

#ifdef __cplusplus
}
#endif

#endif
