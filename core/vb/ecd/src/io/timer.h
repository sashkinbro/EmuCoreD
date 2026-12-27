#ifndef VB_TIMER_H
#define VB_TIMER_H

#include "../base/state.h"
#include "../base/types.h"

#ifdef __cplusplus
extern "C" {
#endif

v810_timestamp_t TIMER_Update(v810_timestamp_t timestamp);

/* When its counter changes next. */
v810_timestamp_t TIMER_NextTick(v810_timestamp_t timestamp);

void TIMER_ResetTS(void);

uint8 TIMER_Read(const v810_timestamp_t timestamp, uint32 A);

void TIMER_Write(const v810_timestamp_t timestamp, uint32 A, uint8 V);

void TIMER_Power(void);

int TIMER_StateAction(StateMem *sm, int load, int data_only);

#ifdef __cplusplus
}
#endif

#endif
