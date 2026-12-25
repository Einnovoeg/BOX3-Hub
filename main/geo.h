// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
// IP-based coarse geolocation used to pick a weather location and UTC offset
// when the user has not entered latitude/longitude in Setup.
#pragma once
#include <stdbool.h>

typedef struct {
  char city[32];   // city name from the lookup (empty if unknown)
  char lat[24];    // latitude text, ready for the weather URL
  char lon[24];    // longitude text, ready for the weather URL
  int utc_offset_s; // current UTC offset in seconds east of UTC (DST aware)
} geo_result_t;

// Blocking lookup via http://ip-api.com/json/ (no API key, plain HTTP).
// Returns true when the location and UTC offset were parsed and validated.
// This leaks the public IP address to ip-api.com; call only when the user has
// left the location empty and the device has a network connection.
bool geo_locate(geo_result_t *out);
