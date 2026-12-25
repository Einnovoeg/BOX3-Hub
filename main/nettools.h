// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include <stdint.h>
// LAWFUL-ONLY network diagnostics. No deauth/evil-twin/karma/portal/handshake/DHCP attacks.
typedef struct {
  char ssid[33];
  uint8_t bssid[6];
  int rssi;
  int channel;
  int auth;
  bool hidden;
} wifi_ap_t;
void nettools_wifi_scan(wifi_ap_t *out, int max, int *n); // active scan, passive display
void nettools_channel_hist(int hist[14]);                  // count APs per 2.4GHz ch
bool nettools_ping_host(const char *ip, int count, int *sent, int *recv,
                        int *min_ms, int *avg_ms, int *max_ms); // ICMP echo
bool nettools_ping_gateway(int *ms);                       // ping sta gateway
bool nettools_tcp_check(const char *ip, int port, int timeout_ms); // connect test (own LAN)
void nettools_wardrive_log(const wifi_ap_t *aps, int n);   // append /sdcard/wardrive.csv if mounted
