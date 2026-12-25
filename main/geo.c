// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "geo.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "geo";
#define GEO_URL "http://ip-api.com/json/?fields=status,city,lat,lon,offset"
#define GEO_MAX_BODY 1024

static char s_body[GEO_MAX_BODY];
static int s_len;

// Collect the JSON response body (small; truncates safely if larger).
static esp_err_t geo_http_evt(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_DATA && s_len < GEO_MAX_BODY - 1) {
    int cp = e->data_len;
    if (s_len + cp >= GEO_MAX_BODY) cp = GEO_MAX_BODY - 1 - s_len;
    memcpy(s_body + s_len, e->data, cp);
    s_len += cp;
  }
  return ESP_OK;
}

bool geo_locate(geo_result_t *out) {
  if (!out) return false;
  memset(out, 0, sizeof(*out));
  s_len = 0;
  s_body[0] = 0;
  esp_http_client_config_t cfg = {
      .url = GEO_URL,
      .event_handler = geo_http_evt,
      .timeout_ms = 8000,
  };
  esp_http_client_handle_t h = esp_http_client_init(&cfg);
  if (!h) {
    ESP_LOGW(TAG, "http client init failed");
    return false;
  }
  esp_err_t err = esp_http_client_perform(h);
  int code = esp_http_client_get_status_code(h);
  esp_http_client_cleanup(h);
  if (err != ESP_OK || code != 200 || s_len <= 0) {
    ESP_LOGW(TAG, "lookup failed err=%s http=%d len=%d", esp_err_to_name(err), code, s_len);
    return false;
  }
  s_body[s_len] = 0;
  cJSON *root = cJSON_Parse(s_body);
  if (!root) {
    ESP_LOGW(TAG, "bad JSON");
    return false;
  }
  bool ok = false;
  cJSON *st = cJSON_GetObjectItem(root, "status");
  if (cJSON_IsString(st) && strcmp(st->valuestring, "success") == 0) {
    cJSON *city = cJSON_GetObjectItem(root, "city");
    cJSON *lat = cJSON_GetObjectItem(root, "lat");
    cJSON *lon = cJSON_GetObjectItem(root, "lon");
    cJSON *off = cJSON_GetObjectItem(root, "offset");
    if (cJSON_IsNumber(lat) && cJSON_IsNumber(lon)) {
      double la = lat->valuedouble, lo = lon->valuedouble;
      if (la >= -90.0 && la <= 90.0 && lo >= -180.0 && lo <= 180.0) {
        snprintf(out->lat, sizeof(out->lat), "%.4f", la);
        snprintf(out->lon, sizeof(out->lon), "%.4f", lo);
        if (cJSON_IsString(city) && city->valuestring)
          snprintf(out->city, sizeof(out->city), "%.31s", city->valuestring);
        if (cJSON_IsNumber(off)) out->utc_offset_s = (int)off->valueint;
        ok = true;
        ESP_LOGI(TAG, "located %s lat=%s lon=%s utc_offset=%d s",
                 out->city[0] ? out->city : "(city unknown)", out->lat, out->lon,
                 out->utc_offset_s);
      }
    }
  }
  cJSON_Delete(root);
  if (!ok) ESP_LOGW(TAG, "lookup did not return a valid location");
  return ok;
}
