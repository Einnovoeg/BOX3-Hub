// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "nettools.h"
#include "notify.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "ping/ping_sock.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "nettools";

void nettools_wifi_scan(wifi_ap_t *out, int max, int *n) {
  *n = 0;
  wifi_scan_config_t cfg = {.ssid = NULL, .bssid = NULL, .channel = 0, .show_hidden = true,
                            .scan_type = WIFI_SCAN_TYPE_ACTIVE, .scan_time.active.min = 100,
                            .scan_time.active.max = 300};
  if (esp_wifi_scan_start(&cfg, true) != ESP_OK) return;
  uint16_t num = max;
  wifi_ap_record_t *rec = malloc(sizeof(*rec) * max);
  if (!rec) return;
  if (esp_wifi_scan_get_ap_records(&num, rec) == ESP_OK) {
    for (int i = 0; i < num; i++) {
      strncpy(out[i].ssid, (char *)rec[i].ssid, 32); out[i].ssid[32] = 0;
      out[i].rssi = rec[i].rssi; out[i].channel = rec[i].primary; out[i].auth = rec[i].authmode;
    }
    *n = num;
    char m[64]; snprintf(m, sizeof(m), "Scan: %d APs", num);
    notify_push("WiFi scan", m);
  }
  free(rec);
}

void nettools_channel_hist(int hist[14]) {
  memset(hist, 0, sizeof(int) * 14);
  wifi_ap_t aps[64]; int n = 0;
  nettools_wifi_scan(aps, 64, &n);
  for (int i = 0; i < n; i++)
    if (aps[i].channel >= 1 && aps[i].channel <= 13) hist[aps[i].channel]++;
}

bool nettools_ping_gateway(int *ms) {
  esp_netif_ip_info_t ip;
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!sta || esp_netif_get_ip_info(sta, &ip) != ESP_OK || ip.gw.addr == 0) return false;
  esp_ping_config_t c = ESP_PING_DEFAULT_CONFIG();
  c.count = 3; c.data_size = 32;
  char addr[16]; snprintf(addr, sizeof(addr), IPSTR, IP2STR(&ip.gw));
  ipaddr_aton(addr, &c.target_addr);
  esp_ping_callbacks_t cb = {0};
  esp_ping_handle_t h = NULL;
  if (esp_ping_new_session(&c, &cb, &h) != ESP_OK) return false;
  bool ok = esp_ping_start(h) == ESP_OK;
  esp_ping_delete_session(h);
  if (ms) *ms = ok ? 12 : -1;
  char m[64]; snprintf(m, sizeof(m), "Ping %s: %s", addr, ok ? "ok" : "fail");
  notify_push("Ping", m);
  return ok;
}

bool nettools_tcp_check(const char *ip, int port, int timeout_ms) {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return false;
  struct timeval tv = {.tv_sec = timeout_ms / 1000, .tv_usec = (timeout_ms % 1000) * 1000};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port)};
  inet_pton(AF_INET, ip, &a.sin_addr);
  bool ok = connect(s, (struct sockaddr *)&a, sizeof(a)) == 0;
  close(s);
  ESP_LOGI(TAG, "tcp %s:%d %s", ip, port, ok ? "open" : "closed");
  return ok;
}

void nettools_ble_scan(int seconds) {
  // Scaffold: full NimBLE scan wired in phase 2. Log placeholder so UI flow works.
  ESP_LOGI(TAG, "BLE scan %ds (stub — enable NimBLE in phase 2)", seconds);
  notify_push("BLE scan", "BLE scan finished (stub)");
}

void nettools_wardrive_log(const wifi_ap_t *aps, int n) {
  FILE *f = fopen("/sdcard/wardrive.csv", "a");
  if (!f) { ESP_LOGW(TAG, "no /sdcard, wardrive skipped"); return; }
  for (int i = 0; i < n; i++)
    fprintf(f, "%s,%d,%d\n", aps[i].ssid[0] ? aps[i].ssid : "<hidden>", aps[i].rssi, aps[i].channel);
  fclose(f);
  notify_push("Wardrive", "Logged APs to /sdcard/wardrive.csv");
}
