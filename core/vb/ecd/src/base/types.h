#ifndef VB_TYPES_H
#define VB_TYPES_H

#include <stdbool.h>
#include <stdint.h>

typedef int8_t int8;
typedef int16_t int16;
typedef int32_t int32;
typedef int64_t int64;

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;

#define INLINE inline
#define NO_INLINE __attribute__((noinline))
#define MDFN_UNLIKELY(n) __builtin_expect((n) != 0, 0)
#define MDFN_LIKELY(n) __builtin_expect((n) != 0, 1)
#define MDFN_ALIGN(n) __attribute__((aligned(n)))

typedef int32 v810_timestamp_t;

#endif
