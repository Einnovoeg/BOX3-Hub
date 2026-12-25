// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Retro TV player ported from Martin78b/corem5s3-tv (GPL-3.0, see NOTICE below).
// Plays /sdcard/*.mjpeg (+ matching .pcm) with CRT scanlines/noise/static,
// channel OSD, shuffle loop. Adapted 320x240 for BOX-3 ST7789.
// File format (same as upstream): .mjpeg = [u32 LE frame_len][JPEG bytes]...,
// .pcm = raw 44100Hz 16-bit mono LE (22050 also accepted, resampled).
// Convert on PC: python3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD
// Current status: frame decode/audio playback is not implemented yet. The task
// only shows messages and paces a preview loop; see tv_player.c for the plan.
void tv_init(void);
bool tv_has_episodes(void);
int tv_episode_count(void);
// Non-blocking: starts the player task and returns immediately.
void tv_play_async(void);
void tv_stop(void);
bool tv_is_playing(void);
// One-shot CRT static burst (used between episodes + menu preview).
void tv_static_burst(void *lv_screen);
