// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Runtime user settings edited from SYSTEM > Setup on the BOX-3.
// Stored in NVS namespace "box3_cfg" so changes survive a reboot.
// Defaults are neutral: empty label, empty latitude/longitude (auto-detected
// from the network, or set in Setup), and "auto" timezone (UTC offset taken
// from the network). Kconfig values are only used when NVS has no saved value.
typedef struct {
  char label[32]; // optional display label for weather/clock (empty = none)
  char lat[24];   // weather latitude text (empty = auto-detect)
  char lon[24];   // weather longitude text (empty = auto-detect)
  char tz[48];    // "auto" or POSIX timezone string (empty is normalized to auto)
} user_settings_t;

// Load defaults and any saved NVS values. Call after nvs_flash_init().
void user_settings_init(void);

// Copy the current settings safely for use by another task.
void user_settings_copy(user_settings_t *out);

// Monotonic counter that changes on every successful save. Tasks can poll it
// to react to edits (for example the weather worker and clock label).
uint32_t user_settings_version(void);

// Validate/copy the fields, save them to NVS, and update the in-memory copy.
// Empty timezone becomes "auto". Returns true when NVS committed the write.
bool user_settings_save(const user_settings_t *cfg);

// Apply the current timezone with setenv/tzset so the clock changes at once.
// When tz is "auto", the UTC offset from user_settings_set_auto_offset() is
// converted to a POSIX TZ string, so daylight saving changes apply too.
void user_settings_apply_timezone(void);

// Store the current UTC offset (seconds east of UTC, from geolocation or
// weather) for the "auto" timezone. Re-applies TZ when the value changes and
// the timezone is set to "auto".
void user_settings_set_auto_offset(int offset_seconds);
