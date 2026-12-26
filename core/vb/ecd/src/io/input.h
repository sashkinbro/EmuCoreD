#ifndef VB_INPUT_H
#define VB_INPUT_H

#include "../base/state.h"
#include "../base/types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* buttons: the pad's bits from A up, as the hardware's registers have them from bit 2. Read at the next frame. */
void VBINPUT_Set(uint16 buttons, bool low_battery);

uint8 VBINPUT_Read(v810_timestamp_t timestamp, uint32 A);

void VBINPUT_Write(v810_timestamp_t timestamp, uint32 A, uint8 V);

void VBINPUT_Frame(void);
int32 VBINPUT_Update(const int32 timestamp);
void VBINPUT_ResetTS(void);

void VBINPUT_Power(void);

int VBINPUT_StateAction(StateMem *sm, int load, int data_only);

#ifdef __cplusplus
}
#endif

#endif
