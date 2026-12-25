// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "nettools.h"
#include "notify.h"
#include "wifi_setup.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "ping/ping_sock.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "nettools";

void nettools_wifi_scan(wifi_ap_t *out, int max, int *n) {
  *n = 0;
  wifi_scan_config_t cfg = {.ssid = NULL, .bssid = NULL, .channel = 0, .show_hidden = true,
                            .scan_type = WIFI_SCAN_TYPE_ACTIVE, .scan_time.active.min = 100,
                            .scan_time.active.max = 300};
  // Stop the reconnect task from calling esp_wifi_connect() during the scan.
  wifi_reconnect_pause(true);
  esp_err_t rc = esp_wifi_scan_start(&cfg, true);
  if (rc == ESP_ERR_WIFI_STATE) {
    // The station is still trying to join an AP. Cancel that attempt, let
    // the driver settle, then scan; reconnect resumes after the scan.
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(150));
    rc = esp_wifi_scan_start(&cfg, true);
  }
  if (rc != ESP_OK) {
    ESP_LOGW(TAG, "wifi scan start failed: %s", esp_err_to_name(rc));
    wifi_reconnect_pause(false);
    return;
  }
  uint16_t num = max;
  wifi_ap_record_t *rec = malloc(sizeof(*rec) * max);
  if (!rec) {
    esp_wifi_clear_ap_list();
    wifi_reconnect_pause(false);
    return;
  }
  if (esp_wifi_scan_get_ap_records(&num, rec) == ESP_OK) {
    for (int i = 0; i < num; i++) {
      strncpy(out[i].ssid, (char *)rec[i].ssid, 32); out[i].ssid[32] = 0;
      memcpy(out[i].bssid, rec[i].bssid, 6);
      out[i].hidden = out[i].ssid[0] == 0;
      out[i].rssi = rec[i].rssi; out[i].channel = rec[i].primary; out[i].auth = rec[i].authmode;
    }
    *n = num;
  }
  free(rec);
  wifi_reconnect_pause(false);
}

void nettools_channel_hist(int hist[14]) {
  memset(hist, 0, sizeof(int) * 14);
  wifi_ap_t aps[64]; int n = 0;
  nettools_wifi_scan(aps, 64, &n);
  for (int i = 0; i < n; i++)
    if (aps[i].channel >= 1 && aps[i].channel <= 13) hist[aps[i].channel]++;
}

typedef struct {
  SemaphoreHandle_t done;
  uint32_t min_ms, max_ms, sum_ms;
  int recv;
} ping_ctx_t;

static void ping_ok_cb(esp_ping_handle_t hdl, void *args) {
  ping_ctx_t *c = (ping_ctx_t *)args;
  uint32_t t = 0;
  if (esp_ping_get_profile(hdl, ESP_PING_PROF_TIMEGAP, &t, sizeof(t)) == ESP_OK) {
    if (c->recv == 0 || t < c->min_ms) c->min_ms = t;
    if (t > c->max_ms) c->max_ms = t;
    c->sum_ms += t;
  }
  c->recv++;
}

static void ping_end_cb(esp_ping_handle_t hdl, void *args) {
  (void)hdl;
  ping_ctx_t *c = (ping_ctx_t *)args;
  xSemaphoreGive(c->done);
}

bool nettools_ping_host(const char *ip, int count, int *sent, int *recv,
                        int *min_ms, int *avg_ms, int *max_ms) {
  ip_addr_t target;
  if (!ip || !ipaddr_aton(ip, &target)) return false;
  ping_ctx_t c = {0};
  c.done = xSemaphoreCreateBinary();
  c.min_ms = 0xFFFFFFFFu;
  if (!c.done) return false;
  if (count < 1) count = 4;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.count = (uint32_t)count;
  cfg.interval_ms = 300;
  cfg.timeout_ms = 1000;
  cfg.data_size = 32;
  cfg.target_addr = target;
  esp_ping_callbacks_t cbs = {
    .cb_args = &c,
    .on_ping_success = ping_ok_cb,
    .on_ping_timeout = NULL,
    .on_ping_end = ping_end_cb,
  };
  esp_ping_handle_t h = NULL;
  bool done = false;
  if (esp_ping_new_session(&cfg, &cbs, &h) == ESP_OK && esp_ping_start(h) == ESP_OK) {
    done = xSemaphoreTake(c.done, pdMS_TO_TICKS(count * (cfg.interval_ms + 1500) + 2000)) == pdTRUE;
  }
  uint32_t req = 0, rep = 0;
  if (h) {
    esp_ping_get_profile(h, ESP_PING_PROF_REQUEST, &req, sizeof(req));
    esp_ping_get_profile(h, ESP_PING_PROF_REPLY, &rep, sizeof(rep));
    esp_ping_delete_session(h);
  }
  vSemaphoreDelete(c.done);
  if (sent) *sent = (int)req;
  if (recv) *recv = (int)rep;
  if (min_ms) *min_ms = c.recv ? (int)c.min_ms : -1;
  if (avg_ms) *avg_ms = c.recv ? (int)(c.sum_ms / (uint32_t)c.recv) : -1;
  if (max_ms) *max_ms = c.recv ? (int)c.max_ms : -1;
  return done || rep > 0;
}

bool nettools_ping_gateway(int *ms) {
  esp_netif_ip_info_t ip;
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (!sta || esp_netif_get_ip_info(sta, &ip) != ESP_OK || ip.gw.addr == 0) return false;
  char addr[16]; snprintf(addr, sizeof(addr), IPSTR, IP2STR(&ip.gw));
  int sent = 0, recv = 0, min = -1, avg = -1, max = -1;
  bool ok = nettools_ping_host(addr, 3, &sent, &recv, &min, &avg, &max);
  if (ms) *ms = ok ? avg : -1;
  char m[64]; snprintf(m, sizeof(m), "Ping %s: %s (%d ms)", addr, ok ? "ok" : "fail", ok ? avg : -1);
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

void nettools_wardrive_log(const wifi_ap_t *aps, int n) {
  FILE *f = fopen("/sdcard/wardrive.csv", "a");
  if (!f) { ESP_LOGW(TAG, "no /sdcard, wardrive skipped"); return; }
  for (int i = 0; i < n; i++)
    fprintf(f, "%s,%d,%d\n", aps[i].ssid[0] ? aps[i].ssid : "<hidden>", aps[i].rssi, aps[i].channel);
  fclose(f);
  notify_push("Wardrive", "Logged APs to /sdcard/wardrive.csv");
}
