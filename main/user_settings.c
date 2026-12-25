// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "user_settings.h"
#include "app_config.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <time.h>

static const char *TAG = "settings";
#define NS "box3_cfg"

static user_settings_t s_cfg;
static uint32_t s_version = 0;
// UTC offset (seconds east of UTC) learned from IP geolocation or the weather
// API. Used only while tz is "auto"; 0 means UTC until the first lookup.
static int s_auto_offset = 0;
static bool s_auto_known = false;
// Guards s_cfg/s_version/auto offset between the LVGL task, the weather worker
// and the 1-second clock tick. The critical sections only copy small values.
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
// Serializes setenv/tzset calls from the UI task and the weather task.
static SemaphoreHandle_t s_tz_mtx = NULL;

// True for the special "auto" timezone marker (empty also means auto).
static bool tz_is_auto(const char *tz) {
  return !tz || !tz[0] || strcasecmp(tz, "auto") == 0;
}

// Build a POSIX TZ string from a UTC offset in seconds east of UTC.
// POSIX inverts the sign: "UTC+8" means 8 hours west of UTC (UTC-8 zone).
static void format_posix_tz(int offset_s, char *out, size_t outn) {
  int posix_s = -offset_s; // POSIX hours are positive west of UTC
  char sign = posix_s < 0 ? '-' : '+';
  int a = posix_s < 0 ? -posix_s : posix_s;
  int hh = a / 3600, mm = (a % 3600) / 60;
  if (offset_s == 0) snprintf(out, outn, "UTC0");
  else if (mm == 0) snprintf(out, outn, "UTC%c%d", sign, hh);
  else snprintf(out, outn, "UTC%c%d:%02d", sign, hh, mm);
}

// Copy src to dst (capacity n), trim leading/trailing whitespace, NUL-terminate.
static void copy_trim(char *dst, size_t n, const char *src) {
  if (!dst || n == 0) return;
  dst[0] = 0;
  if (!src) return;
  while (*src && isspace((unsigned char)*src)) src++;
  size_t len = strlen(src);
  while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
  if (len > n - 1) len = n - 1;
  memcpy(dst, src, len);
  dst[len] = 0;
}

static void set_defaults(user_settings_t *c) {
  memset(c, 0, sizeof(*c));
  copy_trim(c->label, sizeof(c->label), CONFIG_BOX3_ZIPCODE);
  copy_trim(c->lat, sizeof(c->lat), CONFIG_BOX3_WEATHER_LAT);
  copy_trim(c->lon, sizeof(c->lon), CONFIG_BOX3_WEATHER_LON);
  copy_trim(c->tz, sizeof(c->tz), CONFIG_BOX3_TIMEZONE);
  if (tz_is_auto(c->tz)) copy_trim(c->tz, sizeof(c->tz), "auto");
}

// Replace dst with an NVS string when the key exists and fits. A stored empty
// string is valid, so clearing a field in Setup stays cleared after reboot.
static void load_str(nvs_handle_t h, const char *key, char *dst, size_t dstn) {
  size_t len = 0;
  if (nvs_get_str(h, key, NULL, &len) != ESP_OK || len == 0 || len > dstn) return;
  char tmp[64]; // dstn is at most 48, so the stored value always fits here
  if (nvs_get_str(h, key, tmp, &len) != ESP_OK) return;
  copy_trim(dst, dstn, tmp);
}

void user_settings_init(void) {
  user_settings_t next;
  set_defaults(&next);
  if (!s_tz_mtx) s_tz_mtx = xSemaphoreCreateMutex();
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
    load_str(h, "label", next.label, sizeof(next.label));
    load_str(h, "lat", next.lat, sizeof(next.lat));
    load_str(h, "lon", next.lon, sizeof(next.lon));
    load_str(h, "tz", next.tz, sizeof(next.tz));
    // One-time migration from the old firmware, which stored UTC0 when the
    // timezone field was empty. Without this, the clock would stay on UTC.
    size_t marker_len = 0;
    if (nvs_get_str(h, "tzv", NULL, &marker_len) != ESP_OK) {
      if (strcasecmp(next.tz, "UTC0") == 0)
        copy_trim(next.tz, sizeof(next.tz), "auto");
      nvs_set_str(h, "tz", next.tz);
      nvs_set_str(h, "tzv", "2");
      nvs_commit(h);
    }
    nvs_close(h);
  }
  if (tz_is_auto(next.tz)) copy_trim(next.tz, sizeof(next.tz), "auto");
  taskENTER_CRITICAL(&s_mux);
  s_cfg = next;
  s_version++;
  taskEXIT_CRITICAL(&s_mux);
  ESP_LOGI(TAG, "label=%s lat=%s lon=%s tz=%s",
           next.label[0] ? next.label : "(not set)",
           next.lat[0] ? next.lat : "(not set)",
           next.lon[0] ? next.lon : "(not set)", next.tz);
}

void user_settings_copy(user_settings_t *out) {
  if (!out) return;
  taskENTER_CRITICAL(&s_mux);
  *out = s_cfg;
  taskEXIT_CRITICAL(&s_mux);
}

uint32_t user_settings_version(void) {
  taskENTER_CRITICAL(&s_mux);
  uint32_t v = s_version;
  taskEXIT_CRITICAL(&s_mux);
  return v;
}

bool user_settings_save(const user_settings_t *cfg) {
  if (!cfg) return false;
  user_settings_t next;
  memset(&next, 0, sizeof(next));
  copy_trim(next.label, sizeof(next.label), cfg->label);
  copy_trim(next.lat, sizeof(next.lat), cfg->lat);
  copy_trim(next.lon, sizeof(next.lon), cfg->lon);
  copy_trim(next.tz, sizeof(next.tz), cfg->tz);
  if (tz_is_auto(next.tz)) copy_trim(next.tz, sizeof(next.tz), "auto");

  bool ok = false;
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
    esp_err_t e = nvs_set_str(h, "label", next.label);
    if (e == ESP_OK) e = nvs_set_str(h, "lat", next.lat);
    if (e == ESP_OK) e = nvs_set_str(h, "lon", next.lon);
    if (e == ESP_OK) e = nvs_set_str(h, "tz", next.tz);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    ok = (e == ESP_OK);
    if (!ok) ESP_LOGW(TAG, "NVS save failed: %s", esp_err_to_name(e));
  } else {
    ESP_LOGW(TAG, "NVS open failed");
  }

  // Keep the new values in memory even if NVS failed, so the current screen
  // and live clock use what the user just entered.
  taskENTER_CRITICAL(&s_mux);
  s_cfg = next;
  s_version++;
  taskEXIT_CRITICAL(&s_mux);
  return ok;
}

void user_settings_apply_timezone(void) {
  user_settings_t cfg;
  user_settings_copy(&cfg);
  char auto_tz[24] = "UTC0";
  const char *tz = cfg.tz;
  bool auto_mode = tz_is_auto(tz);
  int off = 0;
  bool known = false;
  taskENTER_CRITICAL(&s_mux);
  off = s_auto_offset;
  known = s_auto_known;
  taskEXIT_CRITICAL(&s_mux);
  if (auto_mode) {
    format_posix_tz(off, auto_tz, sizeof(auto_tz));
    tz = auto_tz;
  }
  if (s_tz_mtx) xSemaphoreTake(s_tz_mtx, portMAX_DELAY);
  setenv("TZ", tz, 1);
  tzset();
  if (s_tz_mtx) xSemaphoreGive(s_tz_mtx);
  if (auto_mode) {
    ESP_LOGI(TAG, "timezone auto: %s (%s)", tz,
             known ? "from network" : "UTC until network offset is known");
  } else {
    ESP_LOGI(TAG, "timezone applied: %s", tz);
  }
}

void user_settings_set_auto_offset(int offset_seconds) {
  if (offset_seconds < -14 * 3600) offset_seconds = -14 * 3600;
  if (offset_seconds > 14 * 3600) offset_seconds = 14 * 3600;
  bool changed = false;
  taskENTER_CRITICAL(&s_mux);
  if (!s_auto_known || s_auto_offset != offset_seconds) {
    s_auto_offset = offset_seconds;
    s_auto_known = true;
    changed = true;
  }
  taskEXIT_CRITICAL(&s_mux);
  if (!changed) return;
  user_settings_t cfg;
  user_settings_copy(&cfg);
  if (tz_is_auto(cfg.tz)) user_settings_apply_timezone();
}
