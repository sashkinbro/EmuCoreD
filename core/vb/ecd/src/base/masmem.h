#ifndef VB_MASMEM_H
#define VB_MASMEM_H

#include "types.h"

/* The console and ARM64 are both little-endian. */

static INLINE uint16 LoadU16_LE(const uint16 *a)
{
   return *a;
}

static INLINE void StoreU16_LE(uint16 *a, const uint16 v)
{
   *a = v;
}

static INLINE uint32 LoadU32_LE(const uint32 *a)
{
   return *a;
}

static INLINE void StoreU32_LE(uint32 *a, const uint32 v)
{
   *a = v;
}

#endif
