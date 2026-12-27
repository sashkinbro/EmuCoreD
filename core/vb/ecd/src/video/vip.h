#ifndef VB_VIP_H
#define VB_VIP_H

#include "../base/state.h"
#include "../base/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define VIP_PICTURE_WIDTH 768 /* both eyes, the left one first */
#define VIP_PICTURE_HEIGHT 224

void VIP_Init(void);
void VIP_Power(void);

/* FB[2 buffers][2 eyes][0x6000]: 2 bits per pixel, 64 bytes per column. */
const uint8_t *VIP_FrameBuffers(void);

/* The memories for maps, sprites and layers, and for characters, at 0x20000 and 0x78000. *changes has to grow when a value in
 * them becomes another one. */
void VIP_Memories(uint8 **dram, uint8 **chr, uint64 **changes);

v810_timestamp_t VIP_Update(const v810_timestamp_t timestamp);
void VIP_ResetTS(void);

/* picture: 768x224 pixels (B, G, R, tag: see vip.c), or NULL if nobody looks at this frame. */
void VIP_StartFrame(uint32 *picture);
int32 VIP_PollLimit(int32 timestamp);

uint8 VIP_Read8(v810_timestamp_t timestamp, uint32 A);
uint16 VIP_Read16(v810_timestamp_t timestamp, uint32 A);

void VIP_Write8(v810_timestamp_t timestamp, uint32 A, uint8 V);
void VIP_Write16(v810_timestamp_t timestamp, uint32 A, uint16 V);

int VIP_StateAction(StateMem *sm, int load, int data_only);

#ifdef __cplusplus
}
#endif

#endif
