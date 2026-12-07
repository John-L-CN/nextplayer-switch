// stub.h — test harness access to sdl_stub internals
#pragma once
#include <stdint.h>

int stub_audio_paused(void);
void stub_audio_pump(void *userdata, uint8_t *stream, int len);
uint32_t stub_ticks(void);
void stub_ticks_advance(uint32_t ms);
