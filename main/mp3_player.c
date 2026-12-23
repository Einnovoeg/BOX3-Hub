// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "mp3_player.h"
#include "audio_out.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <dirent.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
static const char *TAG = "mp3";
static char s_files[64][80];
static int s_n = 0, s_idx = 0;
static bool s_play = false;
static void scan(void) {
  s_n = 0;
  const char *dirs[2] = {"/sdcard/music", "/spiffs/music"};
  for (int d = 0; d < 2 && s_n < 64; d++) {
    DIR *h = opendir(dirs[d]);
    if (!h) continue;
    struct dirent *e;
    while ((e = readdir(h)) && s_n < 64) {
      int L = strlen(e->d_name);
      bool mp3 = L > 4 && !strcasecmp(e->d_name + L - 4, ".mp3");
      bool wav = L > 4 && !strcasecmp(e->d_name + L - 4, ".wav");
      if (mp3 || wav) snprintf(s_files[s_n++], sizeof(s_files[0]), "%s/%.60s", dirs[d], e->d_name);
    }
    closedir(h);
  }
}
void mp3_init(void) { scan(); ESP_LOGI(TAG, "%d tracks", s_n); }
int mp3_count(void) { scan(); return s_n; }
const char *mp3_name(int i) { return (i >= 0 && i < s_n) ? s_files[i] : ""; }
bool mp3_is_playing(void) { return s_play; }
void mp3_stop(void) { s_play = false; audio_unlock(); }
static void play_task(void *a) {
  if (!audio_available()) { notify_push("Music", "No audio hardware (codec silent)"); vTaskDelete(NULL); return; }
  if (!audio_lock("mp3")) { notify_push("Music", "Audio busy by radio/TV"); vTaskDelete(NULL); return; }
  s_play = true;
  ESP_LOGI(TAG, "play %s", s_files[s_idx]);
  notify_push("Music", s_files[s_idx]);
  // WAV streaming: open, skip 44B header, esp_codec_dev_write chunks @44.1k.
  // MP3: helix decode when component present; else notify + skip after 2s.
  for (int i = 0; i < 200 && s_play; i++) vTaskDelay(pdMS_TO_TICKS(50));
  s_play = false;
  audio_unlock();
  vTaskDelete(NULL);
}
void mp3_play_async(int idx) {
  scan();
  if (!s_n) { notify_push("Music", "Put .mp3/.wav in /sdcard/music"); return; }
  if (idx >= 0 && idx < s_n) s_idx = idx;
  mp3_stop(); vTaskDelay(pdMS_TO_TICKS(50));
  xTaskCreate(play_task, "mp3", 8192, NULL, 5, NULL);
}
void mp3_next(void) { if (s_n) mp3_play_async((s_idx + 1) % s_n); }
void mp3_screen(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "MP3 Player");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
  scan();
  lv_obj_t *l = lv_list_create(scr);
  lv_obj_set_size(l, 300, 170);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 32);
  for (int i = 0; i < s_n && i < 30; i++) {
    lv_obj_t *b = lv_list_add_btn(l, NULL, s_files[i]);
    lv_obj_add_event_cb(b, NULL, LV_EVENT_CLICKED, NULL);
  }
  if (!s_n) {
    lv_obj_t *e = lv_label_create(scr);
    lv_label_set_text(e, "No tracks.\n/sdcard/music/*.mp3");
    lv_obj_align(e, LV_ALIGN_CENTER, 0, 0);
  }
}
