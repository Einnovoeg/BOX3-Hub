// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
// Internet radio screen and HTTP MP3 playback task.
//
// Station data lives in radio_stations.h, generated from the community-run
// Radio Browser directory (42 countries, 569 plain-HTTP MP3 streams). The UI
// is two levels: a scrollable country list, then the stations of the selected
// country. Tapping a station downloads the HTTP stream, decodes MP3 frames
// with the micro_mp3 streaming decoder (Apache-2.0, forked from OpenCore;
// wrapped for C in mp3_stream.cpp) and writes 16-bit stereo PCM to the shared
// ES8311 speaker through audio_out.c.
//
// Stop behavior: the task never sets s_request itself, it only clears it on
// exit, so a stop pressed right after a tap cannot be overwritten. Every
// network wait is short (connect 1 s, read 250 ms) and checks s_request
// between slices, so a stop takes effect within about 250 ms.
#include "radio.h"
#include "radio_stations.h"
#include "audio_out.h"
#include "mp3_stream.h"
#include "notify.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "lvgl.h"
#include "bsp/esp-box-3.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "radio";

// Size of one network read block fed to the MP3 decoder.
#define RADIO_IN_CAP 4096
// Per-attempt connect/headers timeout. Short so a stop is fast; up to 3
// attempts cover slow servers and redirects.
#define RADIO_CONNECT_TIMEOUT_MS 1000
#define RADIO_CONNECT_ATTEMPTS 3
// Read timeout for the stream. Each timeout returns to the loop, which checks
// s_request, so stop latency stays below this value.
#define RADIO_READ_TIMEOUT_MS 250
// Consecutive empty reads (10 s at 250 ms) before the stream counts as dead.
#define RADIO_STALL_LIMIT 40

// Playback state. s_request is written under s_mtx by the start/stop calls
// and read by the stream task; the stream task only clears it on exit. Only
// one stream task exists at a time: a new start waits for the old task to
// exit first. s_mtx serializes start and stop callers (LVGL task and voice
// task), so a stop cannot be lost between two starts.
static SemaphoreHandle_t s_mtx = NULL;
static volatile bool s_request = false; // true = keep playing the current station
static TaskHandle_t s_task = NULL;      // active stream task, NULL when idle
static int s_idx = -1;                  // flat index into kRadioStations
static volatile int s_playing_idx = -1; // station selected for playback, -1 = none

// Status hint on the station list, updated from the stream task.
static lv_obj_t *s_status_lbl = NULL;

// Update the station-list status line from any task. Safe when the user has
// already left the screen: the label pointer is cleared by its delete event.
static void radio_set_status(const char *text) {
  if (!bsp_display_lock(200)) return; // 200 ms timeout, milliseconds
  if (s_status_lbl) lv_label_set_text(s_status_lbl, text);
  bsp_display_unlock();
}

static void status_deleted_cb(lv_event_t *e) {
  if (lv_event_get_target(e) == s_status_lbl) s_status_lbl = NULL;
}

void radio_init(void) {
  s_mtx = xSemaphoreCreateMutex();
  ESP_LOGI(TAG, "%d countries, %d stations loaded", RADIO_COUNTRY_COUNT,
           RADIO_STATION_COUNT);
}

void radio_stop(void) {
  // Only flags the request; the stream task sees it within one short read
  // timeout, closes the stream and releases the audio lock. Taking the mutex
  // keeps a stop issued during a station switch from landing between the
  // old request being cleared and the new request being set.
  // Clear immediately so an in-flight stream stops even while a station
  // switch holds the mutex, then clear again under the mutex so this stop is
  // ordered after that switch.
  s_request = false;
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_request = false;
  xSemaphoreGive(s_mtx);
}

// ---------- HTTP stream with optional ICY metadata ----------
// Shoutcast/Icecast servers may insert a metadata block every `icy-metaint`
// audio bytes. The block is 1 length byte (in 16-byte units) followed by that
// many bytes of text; it is skipped so the MP3 decoder sees audio only.
typedef struct {
  esp_http_client_handle_t http;
  int metaint;    // audio bytes between metadata blocks, 0 = none
  int since_meta; // audio bytes read since the last metadata block
  int meta_left;  // metadata bytes still to skip
} radio_stream_t;

// One HTTP read. Short read timeouts are retried while playback is requested.
// Returns bytes read (>0), 0 when stopped, -1 on error or stall, -2 when the
// server closed the stream. `*stalls` counts consecutive timeouts.
static int http_read(radio_stream_t *st, void *dst, int len, int *stalls) {
  for (;;) {
    if (!s_request) return 0;
    int r = esp_http_client_read(st->http, (char *)dst, len);
    if (r == -ESP_ERR_HTTP_EAGAIN) {
      if (++*stalls >= RADIO_STALL_LIMIT) return -1;
      continue;
    }
    if (r < 0) return -1;
    if (r == 0) return -2;
    *stalls = 0;
    return r;
  }
}

// Read up to `want` audio bytes, skipping ICY metadata blocks. Returns the
// number of audio bytes (may be less than `want` on end of stream), 0 when
// stopped, -1 on error or stall, -2 when the server closed the stream.
static int stream_read(radio_stream_t *st, uint8_t *dst, int want) {
  int got = 0, stalls = 0;
  while (got < want) {
    // Start of a metadata block: read its length byte (in 16-byte units).
    if (st->metaint > 0 && st->meta_left == 0 && st->since_meta >= st->metaint) {
      uint8_t lb = 0;
      int r = http_read(st, &lb, 1, &stalls);
      if (r <= 0) return got ? got : r;
      st->meta_left = (int)lb * 16;
      st->since_meta = 0;
    }
    // Skip the metadata text.
    if (st->meta_left > 0) {
      uint8_t skip[64];
      int n = st->meta_left < (int)sizeof(skip) ? st->meta_left : (int)sizeof(skip);
      int r = http_read(st, skip, n, &stalls);
      if (r <= 0) return got ? got : r;
      st->meta_left -= r;
      continue;
    }
    // Audio bytes, up to the next metadata block.
    int cap = want - got;
    if (st->metaint > 0 && st->metaint - st->since_meta < cap)
      cap = st->metaint - st->since_meta;
    int r = http_read(st, dst + got, cap, &stalls);
    if (r <= 0) return got ? got : r;
    got += r;
    st->since_meta += r;
  }
  return got;
}

// Buffers that may live in PSRAM to keep the small internal heap free.
static void *radio_alloc(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(n);
}

static void radio_task(void *a) {
  (void)a;
  const int idx = s_idx;
  if (idx < 0 || idx >= RADIO_STATION_COUNT) goto finish;
  const char *nm = kRadioStations[idx].name;
  const char *url = kRadioStations[idx].url;
  char msg[96];
  const char *err = NULL;

  if (!audio_available()) {
    notify_push("Radio", "No audio hardware (codec silent)");
    radio_set_status("No speaker found");
    goto finish;
  }
  if (!audio_lock("radio")) {
    notify_push("Radio", "Audio busy");
    radio_set_status("Audio busy");
    goto finish;
  }

  // A stop pressed between start and this point has cleared s_request: exit
  // before any network or codec work instead of overwriting it.
  if (!s_request) goto unlock;

  snprintf(msg, sizeof(msg), "Tuning %.50s", nm);
  radio_set_status(msg);
  notify_push("Radio", msg);
  ESP_LOGI(TAG, "stream [%d] %s -> %s", idx, nm, url);

  mp3_stream_t *dec = mp3_stream_new();
  uint8_t *inbuf = (uint8_t *)radio_alloc(RADIO_IN_CAP);
  // One decoded frame is at most 1152 samples per channel (4608 bytes).
  int16_t *pcm = (int16_t *)radio_alloc(MP3_STREAM_PCM_BYTES);
  // Mono frames are expanded to stereo here (1152 frames * 2 ch * 2 bytes).
  int16_t *stereo = (int16_t *)radio_alloc(MP3_STREAM_PCM_BYTES);
  esp_http_client_handle_t http = NULL;
  if (!dec || !inbuf || !pcm || !stereo) {
    err = "Out of memory";
    goto cleanup;
  }

  esp_http_client_config_t cfg = {
    .url = url,
    .timeout_ms = RADIO_CONNECT_TIMEOUT_MS,
    .buffer_size = 2048,
    .user_agent = "BOX3-Hub/1.0",
  };
  http = esp_http_client_init(&cfg);
  if (!http) { err = "HTTP init failed"; goto cleanup; }

  // Connect phase: each attempt is bounded by RADIO_CONNECT_TIMEOUT_MS, and
  // the stop flag is checked between attempts. Redirects use one attempt
  // each, so 3 attempts cover two redirects or two retries.
  int status = 0;
  bool connected = false;
  for (int attempt = 0; attempt < RADIO_CONNECT_ATTEMPTS && s_request; attempt++) {
    if (attempt > 0) vTaskDelay(pdMS_TO_TICKS(100));
    if (!s_request) break;
    status = 0;
    bool opened = esp_http_client_open(http, 0) == ESP_OK;
    if (opened) {
      esp_http_client_fetch_headers(http);
      status = esp_http_client_get_status_code(http);
    }
    if (opened && status == 200) { connected = true; break; }
    ESP_LOGW(TAG, "attempt %d: opened=%d http=%d %s", attempt, (int)opened, status, url);
    esp_http_client_close(http);
    if (!opened) continue; // connect or header timeout: try again
    if (status == 301 || status == 302 || status == 303 || status == 307 ||
        status == 308) {
      if (esp_http_client_set_redirection(http) != ESP_OK) { status = 0; break; }
      continue;
    }
    // A real HTTP error answer (404, 403, ...) will not improve on retry.
    if (status != 0) break;
  }
  if (!s_request) goto cleanup; // user stopped during connect
  if (!connected) {
    if (status > 0) snprintf(msg, sizeof(msg), "Stream error (HTTP %d)", status);
    err = status > 0 ? msg : "Cannot reach stream";
    goto cleanup;
  }
  // From here on every read returns within RADIO_READ_TIMEOUT_MS.
  esp_http_client_set_timeout_ms(http, RADIO_READ_TIMEOUT_MS);

  // ICY metadata interval, if the server sends the header.
  radio_stream_t st = {0};
  st.http = http;
  char *icy = NULL;
  if (esp_http_client_get_header(http, "icy-metaint", &icy) == ESP_OK && icy) {
    st.metaint = atoi(icy);
    if (st.metaint < 0 || st.metaint > 65536) st.metaint = 0;
  }
  ESP_LOGI(TAG, "connected, HTTP 200, icy-metaint=%d", st.metaint);

  // Decode loop: read a block -> decode frames until input is consumed or
  // the decoder needs more data -> play PCM through the speaker.
  bool started = false;
  unsigned frames = 0, bad = 0;
  while (s_request && !err) {
    int r = stream_read(&st, inbuf, RADIO_IN_CAP);
    if (r == 0) break; // stopped during read
    if (r < 0) {
      err = (r == -2) ? "Stream ended" : "Stream stalled";
      break;
    }
    const uint8_t *ptr = inbuf;
    size_t avail = (size_t)r;
    while (avail > 0 && s_request && !err) {
      size_t consumed = 0, samples = 0;
      int res = mp3_stream_decode(dec, ptr, avail, pcm, MP3_STREAM_PCM_BYTES,
                                  &consumed, &samples);
      ptr += consumed;
      avail -= consumed;
      if (res == MP3_STREAM_INFO_READY || res == MP3_STREAM_INFO_CHANGED) {
        // New stream format: (re)open the codec at its sample rate. The
        // stream is always opened stereo; mono frames are duplicated below.
        int rate = mp3_stream_sample_rate(dec);
        if (rate < 8000 || rate > 48000 || !audio_open_stream(rate)) {
          err = "Speaker format not supported";
          break;
        }
        ESP_LOGI(TAG, "stream format %d Hz %d ch %d kbps", rate,
                 mp3_stream_channels(dec), mp3_stream_bitrate(dec));
        continue; // decoder needs another call to output the frame
      }
      if (res == MP3_STREAM_ERR_DATA) { bad++; continue; }
      if (res < 0) {
        ESP_LOGW(TAG, "decoder error %d", res);
        err = (res == MP3_STREAM_ERR_NOMEM) ? "Decoder out of memory"
                                            : "MP3 decode failed";
        break;
      }
      if (samples > 0) {
        frames++;
        int ch = mp3_stream_channels(dec);
        const int16_t *out = pcm;
        if (ch == 1) {
          // Mono frame: the decoder returns at most 1152 samples, so the
          // duplicated stereo data fits in stereo[MP3_STREAM_PCM_BYTES / 2].
          for (size_t i = 0; i < samples; i++) {
            stereo[2 * i] = pcm[i];
            stereo[2 * i + 1] = pcm[i];
          }
          out = stereo;
        }
        int bytes = (int)(samples * 2 * sizeof(int16_t));
        if (!started) {
          started = true;
          snprintf(msg, sizeof(msg), "Playing %.50s", nm);
          radio_set_status(msg);
          notify_push("Radio", msg);
        }
        int wr = audio_write_pcm(out, bytes);
        if (wr != 0) {
          ESP_LOGW(TAG, "codec write failed: %d", wr);
          err = "Speaker write failed";
          break;
        }
      }
      // No bytes used and no audio: the decoder holds a partial frame and
      // needs the next network block.
      if (consumed == 0 && samples == 0) break;
    }
  }
  ESP_LOGI(TAG, "stopped: frames=%u bad=%u err=%s", frames, bad, err ? err : "none");

cleanup:
  if (err && s_request) {
    ESP_LOGW(TAG, "playback failed: %s", err);
    radio_set_status(err);
    notify_push("Radio", err);
  } else if (!err && s_playing_idx == idx) {
    radio_set_status("Stopped");
  }
  if (http) esp_http_client_close(http);
  if (http) esp_http_client_cleanup(http);
  if (dec) mp3_stream_delete(dec);
  free(inbuf);
  free(pcm);
  free(stereo);
unlock:
  audio_unlock(); // also closes the PCM stream
finish:
  s_request = false;
  s_playing_idx = -1;
  s_task = NULL;
  vTaskDelete(NULL);
}

void radio_play_async(int idx) {
  if (idx < 0 || idx >= RADIO_STATION_COUNT) return;
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  // Stop the current stream and wait for its task to exit. With the short
  // read timeout this takes about 250 ms; 3 s is only a safety limit.
  s_request = false;
  for (int i = 0; i < 150 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(20));
  if (s_task) {
    xSemaphoreGive(s_mtx);
    ESP_LOGW(TAG, "previous stream did not stop in 3 s");
    notify_push("Radio", "Still stopping previous station");
    return;
  }
  s_idx = idx;
  s_playing_idx = idx;
  // s_request is set true here, before the task runs. If the user taps stop
  // before the task starts, radio_stop() clears it and the task sees that and
  // exits without playing; the task never writes true itself. The task does
  // not take s_mtx, so holding it here cannot deadlock the wait above.
  s_request = true;
  if (xTaskCreate(radio_task, "radio", 10240, NULL, 5, &s_task) != pdPASS) {
    s_task = NULL;
    s_playing_idx = -1;
    s_request = false;
    notify_push("Radio", "Player task failed to start");
  }
  xSemaphoreGive(s_mtx);
}

// ---------- UI ----------
// Top-bar BACK on the country list returns to the menu drawer; BACK on a
// station list returns to the country list. Both callbacks run in the LVGL
// task while the display lock is already held.
static void radio_drawer_cb(lv_event_t *e) {
  (void)e;
  ESP_LOGI(TAG, "BACK -> menu drawer");
  ui_menu_show_drawer(); // also sets state to UI_MENU
}

static void radio_countries_cb(lv_event_t *e) {
  (void)e;
  ESP_LOGI(TAG, "BACK -> radio countries");
  radio_show_countries();
}

static void station_selected_cb(lv_event_t *e) {
  int idx = (int)(intptr_t)lv_event_get_user_data(e);
  if (idx < 0 || idx >= RADIO_STATION_COUNT) return;
  ESP_LOGI(TAG, "selected [%d] %s", idx, kRadioStations[idx].name);
  // Tapping the station that is already playing stops it; any other tap
  // switches to the new station.
  if (idx == s_playing_idx && s_request) {
    radio_stop();
    radio_set_status("Stopped");
    return;
  }
  radio_play_async(idx);
}

static void country_selected_cb(lv_event_t *e) {
  int ci = (int)(intptr_t)lv_event_get_user_data(e);
  if (ci < 0 || ci >= RADIO_COUNTRY_COUNT) return;
  ESP_LOGI(TAG, "country %s", kRadioCountries[ci].country);
  radio_show_stations(ci);
}

// Country list: scrollable rows with the station count per country.
void radio_show_countries(void) {
  lv_obj_t *scr = lv_scr_act();
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_radio, "Radio", "COUNTRIES",
                              radio_drawer_cb, NULL);
  lv_obj_t *l = lv_list_create(c);
  lv_obj_set_size(l, 304, 180);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 2);
  for (int i = 0; i < RADIO_COUNTRY_COUNT; i++) {
    char lbl[64];
    snprintf(lbl, sizeof(lbl), "%.28s  (%d)", kRadioCountries[i].country,
             kRadioCountries[i].count);
    lv_obj_t *b = lv_list_add_btn(l, NULL, lbl);
    lv_obj_add_event_cb(b, country_selected_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)i);
  }
  const char *hint_txt = s_request && s_playing_idx >= 0 ? "Playing - open the station list to stop"
                                                         : "Pick a country to see its stations";
  lv_obj_t *hint = ui_label(c, hint_txt, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -2);
}

// Station list for one country. Each row shows name and bitrate; tapping a
// row starts the playback task for that station (tap again to stop it).
void radio_show_stations(int ci) {
  if (ci < 0 || ci >= RADIO_COUNTRY_COUNT) return;
  const radio_country_t *co = &kRadioCountries[ci];
  lv_obj_t *scr = lv_scr_act();
  char right[16];
  snprintf(right, sizeof(right), "%d", co->count);
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_radio, co->country, right,
                              radio_countries_cb, NULL);
  lv_obj_t *l = lv_list_create(c);
  lv_obj_set_size(l, 304, 180);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 2);
  for (int i = 0; i < co->count; i++) {
    const radio_station_t *s = &co->stations[i];
    char lbl[64];
    if (s->bitrate) snprintf(lbl, sizeof(lbl), "%.35s  %uk", s->name, s->bitrate);
    else snprintf(lbl, sizeof(lbl), "%.40s", s->name);
    lv_obj_t *b = lv_list_add_btn(l, NULL, lbl);
    // Flat index into kRadioStations so playback uses the same table.
    int flat = (int)(co->stations - kRadioStations) + i;
    lv_obj_add_event_cb(b, station_selected_cb, LV_EVENT_CLICKED,
                        (void *)(intptr_t)flat);
  }
  // Status line: tune hint, then "Tuning ...", "Playing ..." or an error.
  int flat0 = (int)(co->stations - kRadioStations);
  const char *initial = "Tap a station to tune";
  if (s_request && s_playing_idx >= flat0 && s_playing_idx < flat0 + co->count)
    initial = "Playing - tap the station again to stop";
  lv_obj_t *hint = ui_label(c, initial, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -2);
  s_status_lbl = hint;
  lv_obj_add_event_cb(hint, status_deleted_cb, LV_EVENT_DELETE, NULL);
}

// Called by the Radio tile: shows the country list.
void radio_screen(void *p) {
  (void)p;
  radio_show_countries();
}
