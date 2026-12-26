#ifndef VB_VSU_H
#define VB_VSU_H

#include "Blip_Buffer.h"
#include "../base/state.h"
#include "../base/types.h"

#ifdef __cplusplus
extern "C" {
#endif

void VSU_Init(Blip_Buffer *bb_l, Blip_Buffer *bb_r);

void VSU_Power(void);

void VSU_Write(int32 timestamp, uint32 A, uint8 V);

void VSU_EndFrame(int32 timestamp);

int VSU_StateAction(StateMem *sm, int load, int data_only);

/* What was last put into the sound buffers: 6 channels, 2 sides. Not part of a save state. */
int32 (*VSU_LastOutput(void))[2];

#ifdef __cplusplus
}
#endif

#endif
