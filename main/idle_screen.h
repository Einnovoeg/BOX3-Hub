// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
// Idle wallpaper: fullscreen skull art from /spiffs (flashed from spiffs/*.jpg).
// Files expected (320x240 JPG, already in repo spiffs/):
//   /spiffs/idle_oni.jpg    (鬼 Chaos — default)
//   /spiffs/idle_skulls.jpg (SkullPaper — alternate, long-press to toggle)
// Falls back to drawn pattern + big 鬼 glyph if files/decoders missing.
void idle_screen_show(void *lv_screen);
void idle_screen_toggle_art(void); // switch oni <-> skulls
