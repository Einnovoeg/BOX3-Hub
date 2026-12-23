// SPDX-License-Identifier: GPL-3.0-or-later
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
