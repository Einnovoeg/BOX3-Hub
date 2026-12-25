// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// WiFi provisioning: scan list -> pick SSID -> big on-screen keyboard ->
// visible (unmasked) password -> join -> save NVS. Boot uses NVS first.
void wifi_setup_show_list(void);   // fullscreen scan + pick screen
bool wifi_load_saved(char *ssid, int ssidn, char *pass, int passn);
void wifi_save(const char *ssid, const char *pass);
bool wifi_join(const char *ssid, const char *pass, int timeout_s); // blocking, task-safe
// Pause/resume automatic reconnect around scans and joins (implemented in main.c).
// Calls nest; resume schedules a delayed retry only if not connected.
void wifi_reconnect_pause(bool pause);
