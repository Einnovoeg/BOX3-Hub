// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include "sdkconfig.h"

// ---- BOX-3 fixed pins (from esp-box-3 BSP + SENSOR schematics) ----
#define BOX3_IR_TX_GPIO       39
#define BOX3_IR_RX_GPIO       38
#define BOX3_RADAR_OUT_GPIO   21
#define BOX3_RADAR_SDA_GPIO   41
#define BOX3_RADAR_SCL_GPIO   40
#define BOX3_BATT_ADC_GPIO    10   // ADC1 CH, 18650 via divider
#define BOX3_AHT30_ADDR       0x38

// Main I2C (codec, touch, IMU, AHT30): SDA 8 / SCL 18 per BSP
#define BOX3_I2C_SDA  8
#define BOX3_I2C_SCL  18

// Neutral defaults (no personal location). Override in menuconfig.
#ifndef CONFIG_BOX3_WIFI_SSID
#define CONFIG_BOX3_WIFI_SSID "myssid"
#endif
#ifndef CONFIG_BOX3_WIFI_PASS
#define CONFIG_BOX3_WIFI_PASS "mypassword"
#endif
// Display-only location label (for example "Home" or a city name). Empty = no label.
#ifndef CONFIG_BOX3_ZIPCODE
#define CONFIG_BOX3_ZIPCODE ""
#endif
// Weather location: empty means auto-detect from the network, or set in Setup.
#ifndef CONFIG_BOX3_WEATHER_LAT
#define CONFIG_BOX3_WEATHER_LAT ""
#endif
#ifndef CONFIG_BOX3_WEATHER_LON
#define CONFIG_BOX3_WEATHER_LON ""
#endif
#ifndef CONFIG_BOX3_TIMEZONE
#define CONFIG_BOX3_TIMEZONE "auto"
#endif
#ifndef CONFIG_BOX3_WEATHER_INTERVAL_MIN
#define CONFIG_BOX3_WEATHER_INTERVAL_MIN 15
#endif

#define BOX3_OPENMETEO_URL_FMT \
  "http://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s" \
  "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m" \
  "&daily=weather_code,temperature_2m_max,temperature_2m_min" \
  "&timezone=auto&temperature_unit=%s&wind_speed_unit=%s"
