// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// MP3/WAV player: plays /sdcard/music/* + /spiffs/music/* via speaker.
// WAV (16-bit PCM) fully streamed; MP3 via helix/esp_audio_codec when linked
// (idf_component.yml can add espressif/esp_audio_codec), else skipped w/ notice.
void mp3_init(void);
int mp3_count(void);
const char *mp3_name(int i);
void mp3_play_async(int idx);
void mp3_next(void);
void mp3_stop(void);
bool mp3_is_playing(void);
void mp3_screen(void *lv_screen);
