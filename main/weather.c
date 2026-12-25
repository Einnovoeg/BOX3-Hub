// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "weather.h"
#include "app_config.h"
#include "user_settings.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>
#include <time.h>

static const char *TAG = "weather";
static bool s_use_f = true;

void weather_init(bool use_f) { s_use_f = use_f; }

const char *weather_icon_for_code(int c) {
  if (c == 0) return "\xE2\x98\x80";            // clear
  if (c <= 3) return "\xE2\x9B\x85";            // cloudy
  if (c <= 48) return "\xE2\x96\x91";           // fog
  if (c <= 67) return "\xE2\x98\x82";           // rain
  if (c <= 77) return "\xE2\x9D\x84";           // snow
  if (c <= 82) return "\xE2\x98\x82";           // showers
  if (c <= 99) return "\xE2\x9A\xA1";           // storm
  return "?";
}

static const char *wmo_desc(int c) {
  if (c == 0) return "Clear";
  if (c == 1) return "Mostly clear";
  if (c == 2) return "Partly cloudy";
  if (c == 3) return "Overcast";
  if (c <= 48) return "Fog";
  if (c <= 57) return "Drizzle";
  if (c <= 67) return "Rain";
  if (c <= 77) return "Snow";
  if (c <= 82) return "Showers";
  if (c == 95) return "Storm";
  if (c >= 96) return "Storm+hail";
  return "Cloudy";
}

#define MAX_BODY 8192
static char s_body[MAX_BODY];
static int s_len;

static esp_err_t http_evt(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_DATA && s_len < MAX_BODY - 1) {
    int cp = e->data_len;
    if (s_len + cp >= MAX_BODY) cp = MAX_BODY - 1 - s_len;
    memcpy(s_body + s_len, e->data, cp);
    s_len += cp;
  }
  return ESP_OK;
}

bool weather_fetch(weather_t *out) {
  memset(out, 0, sizeof(*out));
  out->use_f = s_use_f;
  user_settings_t us;
  user_settings_copy(&us);
  if (!us.lat[0] || !us.lon[0]) {
    ESP_LOGW(TAG, "weather location not set (edit SYSTEM > Setup)");
    return false;
  }
  char url[384];
  snprintf(url, sizeof(url), BOX3_OPENMETEO_URL_FMT,
           us.lat, us.lon,
           s_use_f ? "fahrenheit" : "celsius",
           s_use_f ? "mph" : "kmh");
  ESP_LOGI(TAG, "GET %s", url);
  s_len = 0;
  esp_http_client_config_t cfg = {
    .url = url, .event_handler = http_evt, .timeout_ms = 8000,
  };
  esp_http_client_handle_t h = esp_http_client_init(&cfg);
  if (!h) return false;
  esp_err_t err = esp_http_client_perform(h);
  int code = esp_http_client_get_status_code(h);
  esp_http_client_cleanup(h);
  if (err != ESP_OK || code != 200 || s_len <= 0) {
    ESP_LOGW(TAG, "fetch fail err=%s http=%d len=%d", esp_err_to_name(err), code, s_len);
    return false;
  }
  s_body[s_len] = 0;
  cJSON *root = cJSON_Parse(s_body);
  if (!root) return false;
  bool ok = false;
  // Open-Meteo with timezone=auto returns the local UTC offset (including
  // daylight saving), which the clock uses for the "auto" timezone.
  cJSON *uo = cJSON_GetObjectItem(root, "utc_offset_seconds");
  if (cJSON_IsNumber(uo)) {
    out->utc_offset_s = (int)uo->valueint;
    out->have_offset = true;
  }
  cJSON *cur = cJSON_GetObjectItem(root, "current");
  cJSON *daily = cJSON_GetObjectItem(root, "daily");
  if (cur) {
    cJSON *t = cJSON_GetObjectItem(cur, "temperature_2m");
    cJSON *rh = cJSON_GetObjectItem(cur, "relative_humidity_2m");
    cJSON *fl = cJSON_GetObjectItem(cur, "apparent_temperature");
    cJSON *wc = cJSON_GetObjectItem(cur, "weather_code");
    cJSON *ws = cJSON_GetObjectItem(cur, "wind_speed_10m");
    if (cJSON_IsNumber(t)) out->temp = (float)t->valuedouble;
    if (cJSON_IsNumber(rh)) out->humidity = rh->valueint;
    if (cJSON_IsNumber(fl)) out->feels_like = (float)fl->valuedouble;
    if (cJSON_IsNumber(wc)) out->wcode = wc->valueint;
    if (cJSON_IsNumber(ws)) out->wind = (float)ws->valuedouble;
    snprintf(out->desc, sizeof(out->desc), "%s", wmo_desc(out->wcode));
    ok = true;
  }
  if (daily) {
    cJSON *mx = cJSON_GetObjectItem(daily, "temperature_2m_max");
    cJSON *mn = cJSON_GetObjectItem(daily, "temperature_2m_min");
    if (cJSON_IsArray(mx) && cJSON_GetArraySize(mx) > 0)
      out->temp_max = (float)cJSON_GetArrayItem(mx, 0)->valuedouble;
    if (cJSON_IsArray(mn) && cJSON_GetArraySize(mn) > 0)
      out->temp_min = (float)cJSON_GetArrayItem(mn, 0)->valuedouble;
  }
  time_t now = time(NULL);
  struct tm tmv; localtime_r(&now, &tmv);
  strftime(out->updated, sizeof(out->updated), "%H:%M", &tmv);
  out->valid = ok;
  cJSON_Delete(root);
  ESP_LOGI(TAG, "wx %.1f %s H:%d code=%d (%s)", out->temp, s_use_f ? "F" : "C",
           out->humidity, out->wcode, out->desc);
  return ok;
}

void weather_format(const weather_t *w, char *tmp, int tmpn, char *cond, int condn) {
  if (!w->valid) {
    user_settings_t cfg;
    user_settings_copy(&cfg);
    snprintf(tmp, tmpn, "--");
    snprintf(cond, condn, "%s",
             (cfg.lat[0] && cfg.lon[0]) ? "No weather yet"
                                       : "Set weather location in Setup");
    return;
  }
  snprintf(tmp, tmpn, "%.0f°%s", w->temp, w->use_f ? "F" : "C");
  snprintf(cond, condn, "%s %s  H:%.0f L:%.0f  Hum:%d%%  Wind:%.0f%s",
           weather_icon_for_code(w->wcode), w->desc,
           w->temp_max, w->temp_min, w->humidity, w->wind,
           w->use_f ? "mph" : "kmh");
}
