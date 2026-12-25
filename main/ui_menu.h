// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include "base_detect.h"
// App router: IDLE (skull wallpaper) <-> HOME (clock/wx) <-> MENU drawer + app screens.
// Radar wakes IDLE->HOME; BOOT/main button: IDLE->HOME->MENU->HOME.
// All LVGL calls thread-safe via bsp_display_lock.
void ui_menu_init(base_type_t base, bool has_sd);
void ui_menu_show_idle(void);
void ui_menu_show_home(void);
void ui_menu_show_drawer(void);
void ui_menu_tick_1s(void); // radar + clock refresh + state sync
void ui_menu_on_boot_button(void); // main-button state advance
