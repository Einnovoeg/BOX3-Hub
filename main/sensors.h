// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Room sensor state shared with UI
typedef struct {
  bool present;        // AHT30 found
  float temp_c;
  float humidity;
  bool valid;
} room_env_t;

typedef struct {
  bool present;        // radar usable (SENSOR base)
  bool person;         // currently detecting
  int secs_since_seen; // 120s timeout -> gray icon
} radar_state_t;

void sensors_init(bool has_aht30, bool has_radar);
void sensors_poll_1s(void);           // call every 1s from timer
const room_env_t *room_env(void);
const radar_state_t *radar_state(void);
void radar_set_enabled(bool en);
bool radar_enabled(void);
