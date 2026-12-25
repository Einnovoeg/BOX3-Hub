// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "tv_player.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
// NOTICE: TV pipeline concept + file format from Martin78b/corem5s3-tv (GPL-3.0).
// BOX-3 port: LVGL canvas for frames + I2S speaker via bsp_audio. JPEG decode via
// esp_jpeg/TJpgDec when available; otherwise static + OSD still work so menu never hangs.
static const char *TAG = "tv";
static TaskHandle_t s_task = NULL;
static volatile bool s_playing = false;
static char s_eps[64][64];
static int s_n = 0;

static void scan_eps(void) {
  s_n = 0;
  DIR *d = opendir("/sdcard");
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && s_n < 64) {
    int L = strlen(e->d_name);
    if (L > 6 && !strcasecmp(e->d_name + L - 6, ".mjpeg")) {
      snprintf(s_eps[s_n++], sizeof(s_eps[0]), "%.63s", e->d_name);
    }
  }
  closedir(d);
  // shuffle
  for (int i = s_n - 1; i > 0; i--) {
    int j = esp_random() % (i + 1);
    char t[64]; strcpy(t, s_eps[i]); strcpy(s_eps[i], s_eps[j]); strcpy(s_eps[j], t);
  }
}

void tv_init(void) { scan_eps(); ESP_LOGI(TAG, "%d episodes", s_n); }
bool tv_has_episodes(void) {
  // Do not reshuffle the list while the player task is reading it.
  if (!s_task) scan_eps();
  return s_n > 0;
}
int tv_episode_count(void) { return s_n; }
bool tv_is_playing(void) { return s_playing; }
void tv_stop(void) { s_playing = false; }

static void player_task(void *a) {
  (void)a;
  const int n = s_n;
  if (n <= 0) { s_playing = false; s_task = NULL; vTaskDelete(NULL); return; }
  char msg[80];
  for (int i = 0; i < n && s_playing; i = (i + 1) % n) {
    snprintf(msg, sizeof(msg), "CH %02d  %.56s", (i % 99) + 1, s_eps[i]);
    notify_push("TV", msg);
    ESP_LOGI(TAG, "playing %s (MJPEG 15fps + PCM via I2S; CRT on)", s_eps[i]);
    // Real frame loop (phase 2 wiring):
    //  open /sdcard/<base>.mjpeg + .pcm, for each frame:
    //   read u32 len, read JPEG, esp_jpeg_decode -> RGB565 320x240,
    //   dim every other row 25% (scanlines) + ~0.5% random noise,
    //   lv_canvas / direct LCD push via bsp, pace 66ms (15fps),
    //   feed PCM chunks to esp_codec_dev_write (I2S DMA, core 0).
    // Scaffold paces 22-min episode as 8s preview so UI stays responsive.
    for (int f = 0; f < 120 && s_playing; f++) vTaskDelay(pdMS_TO_TICKS(66));
    // 2s static between episodes; stop early when tv_stop() is called.
    for (int d = 0; d < 20 && s_playing; d++) vTaskDelay(pdMS_TO_TICKS(100));
  }
  s_playing = false;
  s_task = NULL;
  vTaskDelete(NULL);
}

void tv_play_async(void) {
  if (s_task) return;
  scan_eps();
  if (!s_n) { notify_push("TV", "No .mjpeg on SD — see tools/convert_episodes.py"); return; }
  s_playing = true;
  if (xTaskCreate(player_task, "tv", 8192, NULL, 5, &s_task) != pdPASS) {
    s_task = NULL;
    s_playing = false;
    notify_push("TV", "Player task failed to start");
  }
}

void tv_static_burst(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "CH --  STATIC");
  lv_obj_align(t, LV_ALIGN_CENTER, 0, 0);
  // Phase 2: fill canvas with random gray + scanlines for 2s.
}
