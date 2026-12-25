// SPDX-License-Identifier: AGPL-3.0-or-later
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
// PCM stream state: true while esp_codec_dev_open() is active.
static bool s_stream_open = false;
static int s_stream_rate = 0;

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
void audio_unlock(void) {
  // Never leave a PCM stream open for the next owner.
  audio_close_stream();
  s_owner[0] = 0;
  xSemaphoreGive(s_m);
}
const char *audio_owner(void) { return s_owner; }
void audio_set_volume(int pct) {
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  s_vol = pct;
  if (s_spk) esp_codec_dev_set_out_vol(s_spk, s_vol);
}
int audio_get_volume(void) { return s_vol; }

bool audio_open_stream(int sample_rate) {
  if (!s_spk) return false;
  if (sample_rate < 8000 || sample_rate > 48000) return false;
  if (s_stream_open && s_stream_rate == sample_rate) return true;
  if (s_stream_open) {
    esp_codec_dev_close(s_spk);
    s_stream_open = false;
  }
  // Always ask for stereo 16-bit PCM: the ES8311 drives both DAC channels and
  // mono sources (radio streams included) are duplicated to L/R by the caller.
  esp_codec_dev_sample_info_t fs = {0};
  fs.sample_rate = sample_rate;
  fs.channel = 2;
  fs.bits_per_sample = 16;
  int rc = esp_codec_dev_open(s_spk, &fs);
  if (rc != ESP_CODEC_DEV_OK) {
    ESP_LOGE(TAG, "codec open %d Hz failed: %d", sample_rate, rc);
    return false;
  }
  s_stream_open = true;
  s_stream_rate = sample_rate;
  // esp_codec_dev_open resets the DAC gain to its default; re-apply the user
  // volume so the radio/music stream keeps the level set in the UI.
  esp_codec_dev_set_out_vol(s_spk, s_vol);
  ESP_LOGI(TAG, "stream open %d Hz stereo 16-bit", sample_rate);
  return true;
}

int audio_write_pcm(const void *data, int bytes) {
  if (!s_spk || !s_stream_open || !data || bytes <= 0) return -1;
  return esp_codec_dev_write(s_spk, (void *)data, bytes);
}

void audio_close_stream(void) {
  if (s_spk && s_stream_open) esp_codec_dev_close(s_spk);
  s_stream_open = false;
  s_stream_rate = 0;
}
