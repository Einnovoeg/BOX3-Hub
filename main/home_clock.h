// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include "weather.h"
#include "base_detect.h"
// Home clock screen: time/date/weather/animation/status. Owned by ui_menu router.
void home_clock_show(void *parent_is_lv_obj); // pass lv_obj_t* screen
void home_clock_tick_1s(void);                // update time/battery/radar
void home_clock_set_weather(const weather_t *w);
void home_clock_set_base(base_type_t b, bool has_sd, int batt_pct);
void home_clock_notify_badge(int unread);
