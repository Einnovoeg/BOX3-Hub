// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "audio_out.h"
#include "bsp/esp-box-3.h"
#include "esp_codec_dev.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include <string.h>
static const char *TAG = "audio";
static SemaphoreHandle_t s_m;
static char s_owner[32] = "";
static esp_codec_dev_handle_t s_spk;
static int s_vol = 70;
void audio_out_init(void) {
  s_m = xSemaphoreCreateMutex();
  // BSP's speaker/mic init asserts (abort) when the codec is unreachable,
  // so probe the audio ICs first and skip audio entirely if the bus is dead.
  // ES8311 speaker 0x18/0x1E, ES7210 mics 0x40-0x43, all on the main bus.
  static const uint8_t addrs[] = {0x18, 0x1E, 0x40, 0x41, 0x42, 0x43};
  bool found = false;
  i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
  if (bus) {
    for (unsigned i = 0; i < sizeof(addrs); i++) {
      if (i2c_master_probe(bus, addrs[i], 20) == ESP_OK) { found = true; break; }
    }
  }
  if (!found) {
    ESP_LOGW(TAG, "no audio codec on I2C, speaker/mic disabled (boot continues)");
    return;
  }
  bsp_audio_init(NULL);
  s_spk = bsp_audio_codec_speaker_init();
  if (s_spk) esp_codec_dev_set_out_vol(s_spk, s_vol);
  ESP_LOGI(TAG, "speaker ready vol=%d", s_vol);
}
bool audio_available(void) { return s_spk != NULL; }
bool audio_lock(const char *o) {
  if (xSemaphoreTake(s_m, 0) != pdTRUE) return false;
  strncpy(s_owner, o ? o : "?", 31);
  return true;
}
void audio_unlock(void) { s_owner[0] = 0; xSemaphoreGive(s_m); }
const char *audio_owner(void) { return s_owner; }
void audio_set_volume(int p) {
  if (p < 0) p = 0;
  if (p > 100) p = 100;
  s_vol = p;
  if (s_spk) esp_codec_dev_set_out_vol(s_spk, p);
}
int audio_get_volume(void) { return s_vol; }
