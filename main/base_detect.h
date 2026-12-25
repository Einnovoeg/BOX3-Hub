// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>

typedef enum {
  BASE_STANDALONE = 0,   // no dock
  BASE_DOCK,             // Pmod + USB-A host
  BASE_SENSOR,           // T/H + IR + radar + SD + battery
  BASE_EXPANSION,        // BRACKET/BREAD (Pmod only)
} base_type_t;

const char *base_name(base_type_t b);
const char *base_icon(base_type_t b);
// True if AHT30 answered on the dock bus (SDA41/SCL40) rather than main.
bool base_aht30_on_dock(void);
// Full bus scan for the diagnostics screen: "M:18 1E 38\nD:38" (or "-" if none).
// Slow-ish (~1s worst case); call from a task or tap handler, not the 1s tick.
int i2c_scan_report(char *buf, int n);
// Probe I2C/SD at boot. Must be called after bsp_i2c_init(). Never hot-swap.
base_type_t base_detect(bool *out_has_sd, bool *out_has_aht30, bool *out_has_radar);
