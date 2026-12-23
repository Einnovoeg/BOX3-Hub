// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Internet radio: HTTP MP3/AAC streams -> speaker. Presets default to Seattle
// (fits 98118): KEXP 90.3, KNKX Jazz, SomaFM Groove Salad. Add your own in menuconfig.
void radio_init(void);
int radio_count(void);
const char *radio_name(int i);
const char *radio_url(int i);
void radio_play_async(int idx);
void radio_stop(void);
bool radio_is_playing(void);
void radio_screen(void *lv_screen);
