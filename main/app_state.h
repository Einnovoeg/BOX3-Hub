// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Global UI state: IDLE wallpaper -> HOME clock/wx on radar -> MENU drawer.
// IDLE shows /spiffs/idle_*.jpg (your SkullPaper / 鬼 Chaos art, 320x240).
// HOME shows time/date/weather 98118. MENU is full app grid.
// BOOT/main button advances IDLE->HOME->MENU->HOME.
typedef enum { UI_IDLE = 0, UI_HOME, UI_MENU } ui_state_t;
ui_state_t app_state_get(void);
void app_state_set(ui_state_t s);
bool app_state_is_idle(void);
// Called every 1s from main tick with radar person flag.
// If radar available: person=true -> HOME (wake), person=false 120s+ -> IDLE (sleep).
// If no radar: stays in current state (user wakes with BOOT).
void app_state_radar_tick(bool radar_present, bool person, int secs_since_seen);
