// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// LAWFUL-ONLY network diagnostics. No deauth/evil-twin/karma/portal/handshake/DHCP attacks.
typedef struct { char ssid[33]; int rssi; int channel; int auth; } wifi_ap_t;
void nettools_wifi_scan(wifi_ap_t *out, int max, int *n); // active scan, passive display
void nettools_channel_hist(int hist[14]);                  // count APs per 2.4GHz ch
bool nettools_ping_gateway(int *ms);                       // ping sta gateway
bool nettools_tcp_check(const char *ip, int port, int timeout_ms); // connect test (own LAN)
void nettools_ble_scan(int seconds);                       // logs to console + notify
void nettools_wardrive_log(const wifi_ap_t *aps, int n);   // append /sdcard/wardrive.csv if mounted
