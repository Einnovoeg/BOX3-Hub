// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Internet radio: station directory grouped by country (radio_stations.h,
// generated from Radio Browser) with HTTP MP3 streaming playback (Helix
// decoder -> ES8311 speaker via audio_out.c). The UI lists countries ->
// stations; tapping a station plays it, tapping it again stops it.
void radio_init(void);
void radio_play_async(int idx);
void radio_stop(void);
void radio_screen(void *lv_screen);
void radio_show_countries(void);   // assumes the display lock is held
void radio_show_stations(int ci);  // assumes the display lock is held
