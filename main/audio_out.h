// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Shared I2S audio out (speaker ES8311). Init once; MP3/Radio/TV/voice all use it.
// Callers must stop each other via audio_lock() (simple mutex + owner tag).
void audio_out_init(void);
bool audio_lock(const char *owner); // false if someone else holds it
void audio_unlock(void);
const char *audio_owner(void);
void audio_set_volume(int pct); // 0-100
int audio_get_volume(void);
bool audio_available(void); // false = codec unreachable, music/radio/voice degraded

// ---- PCM stream output ----------------------------------------------------
// Open the speaker for 16-bit stereo PCM at sample_rate Hz. If a stream is
// already open at another rate, it is closed and reopened (the ES8311 and I2S
// clock are reconfigured). Returns false if the codec rejected the format.
bool audio_open_stream(int sample_rate);
// Write interleaved 16-bit stereo PCM. Blocks while the I2S DMA drains.
// Returns 0 (ESP_CODEC_DEV_OK) on success, a negative codec error otherwise.
int audio_write_pcm(const void *data, int bytes);
// Close the PCM stream (mutes the DAC and frees the I2S DMA buffers).
void audio_close_stream(void);
