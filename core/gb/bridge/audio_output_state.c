/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "gb.h"
#include "audio_output_state.h"
#include <string.h>

size_t emucoredAudioOutputSize(void) { return sizeof(((GB_gameboy_t *)0)->apu_output); }
void emucoredSaveAudioOutput(const GB_gameboy_t *gb, void *to) {
  memcpy(to, &gb->apu_output, sizeof(gb->apu_output));
}
void emucoredLoadAudioOutput(GB_gameboy_t *gb, const void *from) {
  memcpy(&gb->apu_output, from, sizeof(gb->apu_output));
}
