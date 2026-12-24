/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
struct GB_gameboy_s;
/* The filters of the sound output are not part of a save state. Without them every return from a
 * frame shown ahead would leave a small step in the sound. */
size_t emucoredAudioOutputSize(void);
void emucoredSaveAudioOutput(const struct GB_gameboy_s *gb, void *to);
void emucoredLoadAudioOutput(struct GB_gameboy_s *gb, const void *from);
#ifdef __cplusplus
}
#endif
