// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Retro TV player ported from Martin78b/corem5s3-tv (GPL-3.0, see
// THIRD_PARTY_NOTICES.txt). Plays /sdcard/*.mjpeg (+ matching .pcm) with CRT
// scanlines/noise, channel OSD, and a shuffle loop, 320x240 on the BOX-3.
// File format (same as upstream): .mjpeg = [u32 LE frame_len][JPEG bytes]...,
// .pcm = raw 44100 Hz 16-bit mono LE.
// Convert on PC: python3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD
void tv_init(void);
bool tv_has_episodes(void);
int tv_episode_count(void);
// Build the full-screen video canvas (call with the display lock held).
// Returns false if the framebuffer could not be allocated.
bool tv_screen(void *lv_scr);
// Non-blocking: starts the player task and returns immediately.
void tv_play_async(void);
// Stop the player task and wait for it to exit (up to 3 s).
void tv_stop(void);
// Free the framebuffer and clear canvas pointers. Call after tv_stop() with
// the display lock held, before the screen is rebuilt or cleared.
void tv_close_screen(void);
bool tv_is_playing(void);
