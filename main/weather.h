// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>

typedef struct {
  float temp;      // display units (F or C per config)
  float temp_min;
  float temp_max;
  float feels_like;
  int humidity;    // %
  float wind;      // mph or km/h
  int wcode;       // open-meteo weather_code
  char desc[32];
  char updated[32];
  bool valid;
  bool use_f;
  int utc_offset_s;  // UTC offset reported by Open-Meteo for this location
  bool have_offset;  // true when utc_offset_s is valid
} weather_t;

void weather_init(bool use_f);
bool weather_fetch(weather_t *out); // blocking HTTP, call from worker task
const char *weather_icon_for_code(int code);
void weather_format(const weather_t *w, char *tmp, int tmpn, char *cond, int condn);
