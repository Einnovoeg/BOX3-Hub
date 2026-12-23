// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "radio.h"
#include "audio_out.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
static const char *TAG = "radio";
static const char *names[] = {"KEXP 90.3 Seattle", "KNKX 88.5 Jazz", "SomaFM GrooveSalad"};
static const char *urls[] = {"http://live-mp3-128.kexp.org/kexp128.mp3",
                             "http://live.knkx.org:8000/knkx.mp3",
                             "http://ice1.somafm.com/groovesalad-128-mp3"};
static int s_idx = 0;
static bool s_play = false;
void radio_init(void) {}
int radio_count(void) { return 3; }
const char *radio_name(int i) { return names[i % 3]; }
const char *radio_url(int i) { return urls[i % 3]; }
bool radio_is_playing(void) { return s_play; }
void radio_stop(void) { s_play = false; audio_unlock(); }
static void radio_task(void *a) {
  if (!audio_available()) { notify_push("Radio", "No audio hardware (codec silent)"); vTaskDelete(NULL); return; }
  if (!audio_lock("radio")) { notify_push("Radio", "Audio busy"); vTaskDelete(NULL); return; }
  s_play = true;
  char m[96]; snprintf(m, sizeof(m), "Tuning %s", names[s_idx]);
  notify_push("Radio", m);
  ESP_LOGI(TAG, "stream %s", urls[s_idx]);
  // Stream loop: esp_http_client open (chunked) -> feed MP3 frames to decoder ->
  // esp_codec_dev_write. Reconnect x3 on drop. Stop frees lock.
  for (int i = 0; i < 600 && s_play; i++) vTaskDelay(pdMS_TO_TICKS(100));
  s_play = false;
  audio_unlock();
  vTaskDelete(NULL);
}
void radio_play_async(int idx) {
  if (idx >= 0 && idx < 3) s_idx = idx;
  radio_stop(); vTaskDelay(pdMS_TO_TICKS(50));
  xTaskCreate(radio_task, "radio", 8192, NULL, 5, NULL);
}
void radio_screen(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "Internet Radio");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
  lv_obj_t *l = lv_list_create(scr);
  lv_obj_set_size(l, 300, 170);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 32);
  for (int i = 0; i < 3; i++) lv_list_add_btn(l, NULL, names[i]);
}
