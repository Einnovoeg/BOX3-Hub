// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
//
// Music player: plays /sdcard/music/*.mp3|*.wav and /spiffs/music/* from the
// speaker. WAV (16-bit PCM, mono or stereo) is streamed directly; MP3 is
// decoded with the same micro_mp3 wrapper as the internet radio
// (main/mp3_stream.cpp). Stream buffers live in PSRAM so internal RAM stays
// free. The speaker is shared: audio_lock("mp3") keeps the radio and TV out
// while a track plays.
#include "mp3_player.h"
#include "audio_out.h"
#include "mp3_stream.h"
#include "notify.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "lvgl.h"
#include "bsp/esp-box-3.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static const char *TAG = "mp3";

#define MP3_IN_CAP 4096                 // network/file read block
#define MP3_PCM_BYTES MP3_STREAM_PCM_BYTES // one decoded frame max (4608)

static char s_files[64][80];
static int s_n = 0;
static int s_idx = -1;         // track requested for playback
static volatile int s_playing = -1; // track playing, -1 = none
static int s_sr = 0;           // sample rate of the open stream
static volatile bool s_stop = false;
static TaskHandle_t s_task = NULL;
static SemaphoreHandle_t s_mtx = NULL;
// Status line under the track list; cleared by its delete callback.
static lv_obj_t *s_status = NULL;

// Buffers that may live in PSRAM to keep the small internal heap free.
static void *mp3_alloc(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : malloc(n);
}

// Rescan the music folders. Does not touch s_idx/s_playing: a rescan while
// a track plays must not move the NEXT position.
static void scan(void) {
  s_n = 0;
  const char *dirs[2] = {"/sdcard/music", "/spiffs/music"};
  for (int d = 0; d < 2; d++) {
    DIR *h = opendir(dirs[d]);
    if (!h) continue;
    struct dirent *e;
    while ((e = readdir(h)) && s_n < 64) {
      int L = (int)strlen(e->d_name);
      bool mp3 = L > 4 && !strcasecmp(e->d_name + L - 4, ".mp3");
      bool wav = L > 4 && !strcasecmp(e->d_name + L - 4, ".wav");
      if (mp3 || wav)
        snprintf(s_files[s_n++], sizeof(s_files[0]), "%s/%.60s", dirs[d], e->d_name);
    }
    closedir(h);
  }
}

static void mp3_set_status(const char *text) {
  if (!bsp_display_lock(200)) return; // 200 ms timeout (milliseconds)
  if (s_status) lv_label_set_text(s_status, text);
  bsp_display_unlock();
}

static void status_deleted_cb(lv_event_t *e) {
  if (lv_event_get_target(e) == s_status) s_status = NULL;
}

void mp3_init(void) {
  if (!s_mtx) s_mtx = xSemaphoreCreateMutex();
  scan();
  ESP_LOGI(TAG, "%d tracks", s_n);
}
int mp3_count(void) { return s_n; }
const char *mp3_name(int i) { return (i >= 0 && i < s_n) ? s_files[i] : ""; }
bool mp3_is_playing(void) { return s_playing >= 0 && s_task != NULL; }

// ---- WAV header -----------------------------------------------------------

// Read the RIFF header of a 16-bit PCM WAV file and leave the file at the
// start of the audio data. Returns false for other formats (compressed WAV,
// 8/24-bit, bad file).
static bool wav_open(FILE *f, int *rate, int *channels) {
  uint8_t h[12];
  if (fread(h, 1, 12, f) != 12) return false;
  if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return false;
  bool have_fmt = false, have_data = false;
  long data_pos = 0, data_len = 0;
  uint16_t fmt = 0, ch = 0, bits = 0;
  uint32_t sr = 0;
  // Walk the chunks; WAV allows extra chunks (LIST, fact, ...) in any order.
  for (int guard = 0; guard < 32; guard++) {
    uint8_t ch_hdr[8];
    if (fread(ch_hdr, 1, 8, f) != 8) break;
    uint32_t len = (uint32_t)ch_hdr[4] | ((uint32_t)ch_hdr[5] << 8) |
                   ((uint32_t)ch_hdr[6] << 16) | ((uint32_t)ch_hdr[7] << 24);
    long body = ftell(f);
    if (!memcmp(ch_hdr, "fmt ", 4)) {
      uint8_t fmtbuf[16];
      if (len < 16 || fread(fmtbuf, 1, 16, f) != 16) return false;
      fmt = (uint16_t)(fmtbuf[0] | (fmtbuf[1] << 8));
      ch = (uint16_t)(fmtbuf[2] | (fmtbuf[3] << 8));
      sr = (uint32_t)fmtbuf[4] | ((uint32_t)fmtbuf[5] << 8) |
           ((uint32_t)fmtbuf[6] << 16) | ((uint32_t)fmtbuf[7] << 24);
      bits = (uint16_t)(fmtbuf[14] | (fmtbuf[15] << 8));
      have_fmt = true;
    } else if (!memcmp(ch_hdr, "data", 4)) {
      data_pos = body;
      data_len = (long)len;
      have_data = true;
    }
    // Chunks are word-aligned: skip the body plus one pad byte if odd.
    fseek(f, body + (long)len + (long)(len & 1), SEEK_SET);
    if (have_fmt && have_data) break;
  }
  if (!have_fmt || !have_data) return false;
  if (fmt != 1 || bits != 16 || (ch != 1 && ch != 2) || sr < 8000 || sr > 48000) {
    ESP_LOGW(TAG, "unsupported WAV fmt=%u bits=%u ch=%u rate=%lu",
             fmt, bits, ch, (unsigned long)sr);
    return false;
  }
  if (fseek(f, data_pos, SEEK_SET) != 0) return false;
  (void)data_len;
  *rate = (int)sr;
  *channels = ch;
  return true;
}

// ---- Playback task --------------------------------------------------------

static void play_task(void *a) {
  (void)a;
  const int idx = s_idx;
  if (idx < 0 || idx >= s_n) goto finish;
  // Copy the path: a later scan() may rewrite s_files while we play.
  char path[96];
  snprintf(path, sizeof(path), "%.95s", s_files[idx]);
  const char *name = strrchr(path, '/');
  name = name ? name + 1 : path;
  char msg[96];
  const char *err = NULL;
  bool started = false;
  FILE *f = NULL;

  if (!audio_available()) {
    notify_push("Music", "No audio hardware (codec silent)");
    mp3_set_status("No speaker found");
    goto finish;
  }
  if (!audio_lock("mp3")) {
    notify_push("Music", "Audio busy by radio/TV");
    mp3_set_status("Audio busy");
    goto finish;
  }
  if (s_stop) goto unlock; // stop pressed right after start

  s_sr = 0;
  f = fopen(path, "rb");
  if (!f) {
    err = "Cannot open file";
    goto unlock;
  }

  bool is_wav = strcasecmp(path + strlen(path) - 4, ".wav") == 0;
  uint8_t *inbuf = (uint8_t *)mp3_alloc(MP3_IN_CAP);
  // Decoded mono frame plus the same frame duplicated to stereo.
  int16_t *pcm = (int16_t *)mp3_alloc(MP3_PCM_BYTES);
  int16_t *stereo = (int16_t *)mp3_alloc(MP3_PCM_BYTES);
  if (!inbuf || !pcm || !stereo) {
    err = "Out of memory";
    goto cleanup;
  }

  snprintf(msg, sizeof(msg), "Playing %.40s", name);
  mp3_set_status(msg);
  notify_push("Music", msg);
  ESP_LOGI(TAG, "play %s", path);

  if (is_wav) {
    int rate = 0, ch = 0;
    if (!wav_open(f, &rate, &ch)) {
      err = "Unsupported WAV (need 16-bit PCM)";
      goto cleanup;
    }
    if (!audio_open_stream(rate)) {
      err = "Speaker format not supported";
      goto cleanup;
    }
    s_sr = rate;
    // Read 4 KB blocks. Mono files are duplicated to stereo here because the
    // speaker stream is always opened as stereo 16-bit.
    while (!s_stop) {
      size_t n = fread(inbuf, 1, MP3_IN_CAP, f);
      if (n == 0) break;
      n &= (ch == 2) ? ~(size_t)3 : ~(size_t)1; // whole samples / pairs
      if (n == 0) continue;
      int bytes;
      const int16_t *out;
      if (ch == 1) {
        int samples = (int)(n / 2);
        for (int i = 0; i < samples; i++) {
          stereo[2 * i] = ((int16_t *)inbuf)[i];
          stereo[2 * i + 1] = ((int16_t *)inbuf)[i];
        }
        out = stereo;
        bytes = samples * 4;
      } else {
        out = (const int16_t *)inbuf;
        bytes = (int)n;
      }
      if (audio_write_pcm(out, bytes) != 0) {
        err = "Speaker write failed";
        break;
      }
      started = true;
    }
  } else {
    mp3_stream_t *dec = mp3_stream_new();
    if (!dec) {
      err = "Out of memory";
      goto cleanup;
    }
    bool eof = false;
    while (!s_stop && !err && !eof) {
      size_t got = fread(inbuf, 1, MP3_IN_CAP, f);
      if (got == 0) eof = true;
      if (got == 0 && !started) {
        err = "Cannot read MP3";
        break;
      }
      const uint8_t *ptr = inbuf;
      size_t avail = got;
      while (avail > 0 && !s_stop && !err) {
        size_t consumed = 0, samples = 0;
        int res = mp3_stream_decode(dec, ptr, avail, pcm, MP3_PCM_BYTES,
                                    &consumed, &samples);
        ptr += consumed;
        avail -= consumed;
        if (res == MP3_STREAM_INFO_READY || res == MP3_STREAM_INFO_CHANGED) {
          int rate = mp3_stream_sample_rate(dec);
          if (rate < 8000 || rate > 48000 || !audio_open_stream(rate)) {
            err = "Speaker format not supported";
            break;
          }
          s_sr = rate;
          ESP_LOGI(TAG, "mp3 %d Hz %d ch %d kbps", rate,
                   mp3_stream_channels(dec), mp3_stream_bitrate(dec));
          continue; // decoder needs another call to output the frame
        }
        if (res == MP3_STREAM_ERR_DATA) continue; // skip corrupt frame
        if (res < 0) {
          ESP_LOGW(TAG, "decoder error %d", res);
          err = (res == MP3_STREAM_ERR_NOMEM) ? "Decoder out of memory"
                                              : "MP3 decode failed";
          break;
        }
        if (samples > 0) {
          int ch = mp3_stream_channels(dec);
          const int16_t *out = pcm;
          if (ch == 1) {
            for (size_t i = 0; i < samples; i++) {
              stereo[2 * i] = pcm[i];
              stereo[2 * i + 1] = pcm[i];
            }
            out = stereo;
          }
          if (audio_write_pcm(out, (int)(samples * 2 * sizeof(int16_t))) != 0) {
            err = "Speaker write failed";
            break;
          }
          started = true;
        }
        if (consumed == 0 && samples == 0) break; // need the next file block
      }
    }
    mp3_stream_delete(dec);
  }

cleanup:
  if (err && !s_stop) {
    ESP_LOGW(TAG, "playback failed: %s", err);
    mp3_set_status(err);
    notify_push("Music", err);
  } else if (started) {
    ESP_LOGI(TAG, "finished %s sr=%d", path, s_sr);
    mp3_set_status(s_stop ? "Stopped" : "Finished");
  }
  free(inbuf);
  free(pcm);
  free(stereo);
  if (f) fclose(f);
unlock:
  audio_unlock(); // also closes the PCM stream
finish:
  s_stop = false;
  s_playing = -1;
  s_task = NULL;
  vTaskDelete(NULL);
}

void mp3_play_async(int idx) {
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  scan();
  if (!s_n) {
    xSemaphoreGive(s_mtx);
    notify_push("Music", "Put .mp3/.wav in /sdcard/music");
    return;
  }
  if (idx < 0 || idx >= s_n) idx = 0;
  // Stop the current track and wait for the task to exit (reads/writes are
  // a few KB, so this is normally under 100 ms; 3 s is a safety limit).
  s_stop = true;
  for (int i = 0; i < 150 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(20));
  if (s_task) {
    xSemaphoreGive(s_mtx);
    ESP_LOGW(TAG, "previous track did not stop in 3 s");
    notify_push("Music", "Still stopping previous track");
    return;
  }
  s_idx = idx;
  s_playing = idx;
  // Clear the stop flag before the task starts. A stop from the UI or voice
  // after this point sets it again, and the task checks it before any audio
  // work. The task never takes s_mtx, so holding the mutex here is safe.
  s_stop = false;
  if (xTaskCreate(play_task, "mp3", 10240, NULL, 5, &s_task) != pdPASS) {
    s_task = NULL;
    s_playing = -1;
    notify_push("Music", "Player task failed to start");
  }
  xSemaphoreGive(s_mtx);
}

void mp3_stop(void) {
  // Clear at once so a playing task stops even while a switch holds the
  // mutex, then again under the mutex so this stop is ordered last.
  s_stop = true;
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_stop = true;
  for (int i = 0; i < 150 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(20));
  xSemaphoreGive(s_mtx);
}

void mp3_next(void) {
  if (!s_n) return;
  // Next = after the playing track when known, else after the last request.
  int base = s_playing >= 0 ? s_playing : s_idx;
  int next = (base >= 0 ? base + 1 : 0) % s_n;
  mp3_play_async(next);
}

// ---- UI -------------------------------------------------------------------

static void mp3_drawer_cb(lv_event_t *e) {
  (void)e;
  ui_menu_show_drawer();
}

static void track_cb(lv_event_t *e) {
  int idx = (int)(intptr_t)lv_event_get_user_data(e);
  if (idx < 0 || idx >= s_n) return;
  // Tap the playing track again to stop it; any other tap switches track.
  if (idx == s_playing && s_task && !s_stop) {
    mp3_stop();
    mp3_set_status("Stopped");
    return;
  }
  mp3_play_async(idx);
}

static void stop_cb(lv_event_t *e) {
  (void)e;
  mp3_stop();
  mp3_set_status("Stopped");
}

static void next_cb(lv_event_t *e) {
  (void)e;
  mp3_next();
}

void mp3_screen(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_music, "Music", "MP3/WAV", mp3_drawer_cb, NULL);
  scan();
  lv_obj_t *l = lv_list_create(c);
  lv_obj_set_size(l, 304, 138);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 2);
  for (int i = 0; i < s_n && i < 30; i++) {
    const char *nm = strrchr(s_files[i], '/');
    nm = nm ? nm + 1 : s_files[i];
    lv_obj_t *b = lv_list_add_btn(l, NULL, nm);
    lv_obj_add_event_cb(b, track_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  if (!s_n) {
    lv_obj_t *e = ui_label(c, "No tracks.\nPut .mp3 or .wav in /sdcard/music",
                           &lv_font_montserrat_12, UI_MUTED);
    lv_label_set_long_mode(e, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(e, 260);
    lv_obj_set_style_text_align(e, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(e, LV_ALIGN_TOP_MID, 0, 150);
  }
  // STOP and NEXT buttons plus a one-line status hint.
  lv_obj_t *stop = ui_button(c, NULL, "STOP", UI_RED, stop_cb, NULL);
  lv_obj_align(stop, LV_ALIGN_BOTTOM_LEFT, 4, -2);
  lv_obj_t *next = ui_button(c, NULL, "NEXT", UI_ACCENT, next_cb, NULL);
  lv_obj_align(next, LV_ALIGN_BOTTOM_LEFT, 88, -2);
  const char *initial = "Tap a track to play";
  if (s_playing >= 0 && s_task) initial = "Playing - tap again or STOP";
  lv_obj_t *st = ui_label(c, initial, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(st, LV_ALIGN_BOTTOM_RIGHT, -6, -6);
  s_status = st;
  lv_obj_add_event_cb(st, status_deleted_cb, LV_EVENT_DELETE, NULL);
}
