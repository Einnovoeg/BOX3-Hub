// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "voice_assistant.h"
#include "notify.h"
#include "ui_menu.h"
#include "mp3_player.h"
#include "radio.h"
#include "audio_out.h"
#include "tv_player.h"
#include "bsp/esp-box-3.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
static const char *TAG = "voice";
static bool s_mic = false, s_listen = false;
// Full ESP-SR ("Hi ESP" + ~10 commands) needs model partition (see esp-sr docs).
// Default build runs push-to-talk: hold BOOT 1s or tap Voice tile -> 6s listen window.
// If esp-sr wakenet is linked (CONFIG_BOX3_VOICE_SR), hook it here; else stub dispatch
// via console command names so UI/voice-command mapping is already testable.
void voice_init(void) {
  if (!audio_available()) {
    ESP_LOGW(TAG, "no audio hw, mic disabled (boot continues)");
    return;
  }
  if (bsp_audio_codec_microphone_init()) { s_mic = true; ESP_LOGI(TAG, "mic ready"); }
  else ESP_LOGW(TAG, "mic init failed");
}
bool voice_present(void) { return s_mic; }
bool voice_is_listening(void) { return s_listen; }
void voice_stop(void) { s_listen = false; }
static void dispatch(const char *cmd) {
  ESP_LOGI(TAG, "cmd: %s", cmd);
  if (strstr(cmd, "menu")) ui_menu_show_drawer();
  else if (strstr(cmd, "home") || strstr(cmd, "clock")) ui_menu_show_home();
  else if (strstr(cmd, "music") || strstr(cmd, "play")) mp3_play_async(0);
  else if (strstr(cmd, "radio")) radio_play_async(0);
  else if (strstr(cmd, "tv")) tv_play_async();
  else if (strstr(cmd, "stop")) { mp3_stop(); radio_stop(); tv_stop(); }
  else notify_push("Voice", cmd);
}
static void listen_task(void *a) {
  s_listen = true;
  notify_push("Voice", "Listening 6s: time/weather/menu/play/radio/tv/stop");
  // Phase 2: read 6s I2S mic -> wakenet/command model -> dispatch().
  // Scaffold waits 6s so button flow + timeout UX can be verified now.
  for (int i = 0; i < 60 && s_listen; i++) vTaskDelay(pdMS_TO_TICKS(100));
  s_listen = false;
  vTaskDelete(NULL);
}
void voice_listen_async(void) {
  if (s_listen) return;
  xTaskCreate(listen_task, "voice", 6144, NULL, 5, NULL);
}
