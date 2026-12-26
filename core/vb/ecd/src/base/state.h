#ifndef _STATE_H
#define _STATE_H

#include <stdbool.h>
#include <stdint.h>

/* Flag for a single, >= 1 byte native-endian variable */
#define ECDSTATE_RLSB            0x80000000
/* 32-bit native-endian elements */
#define ECDSTATE_RLSB32          0x40000000
/* 16-bit native-endian elements */
#define ECDSTATE_RLSB16          0x20000000
/* 64-bit native-endian elements */
#define ECDSTATE_RLSB64          0x10000000

#define ECDSTATE_BOOL		  0x08000000

typedef struct
{
   uint8_t *data;
   uint32_t loc;
   uint32_t len;
   uint32_t malloced;
   /* Caller's buffer of malloced bytes, never reallocated: writes past it
    * are dropped but still counted in len. With data NULL only len is
    * counted. */
   uint32_t fixed;
} StateMem;

typedef struct
{
   void *v;		/* Pointer to the variable/array */
   uint32_t size;		/* Length, in bytes, of the data to be saved EXCEPT:
                      *  In the case of ECDSTATE_BOOL, it is the
                      *  number of bool elements to save(bool is not always 1-byte).
                      *  If 0, the subchunk isn't saved.
                      */
   uint32_t flags;	/* Flags */
   const char *name;	/* Name */
} SFORMAT;

/* State-Section Descriptor */
struct SSDescriptor
{
   SFORMAT *sf;
   const char *name;
   bool optional;
};

#ifdef __cplusplus
extern "C" {
#endif

int EcdState_Save(void *st, int a, int b, const void *c, const void *d, const void *e);
int EcdState_Load(void *st, int a, int b);

int EcdState_Action(void *st, int load, int data_only, SFORMAT *sf, const char *name, bool optional);

#ifdef __cplusplus
}
#endif

#endif
