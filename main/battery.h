// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// 18650 on SENSOR base, ADC GPIO10. Returns -1 if no sensor base.
void battery_init(bool has_sensor);
int battery_percent(void);   // 0-100 or -1
float battery_voltage(void); // volts or -1
bool battery_present(void);
