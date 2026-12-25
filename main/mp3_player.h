// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Music player: plays /sdcard/music/*.mp3|*.wav and /spiffs/music/* via the
// speaker. WAV must be 16-bit PCM (mono or stereo, 8-48 kHz) and is streamed
// directly. MP3 is decoded with the micro_mp3 wrapper (main/mp3_stream.cpp).
void mp3_init(void);
int mp3_count(void);
const char *mp3_name(int i);
void mp3_play_async(int idx);
void mp3_next(void);
void mp3_stop(void);
bool mp3_is_playing(void);
void mp3_screen(void *lv_screen);
