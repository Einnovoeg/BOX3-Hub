// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "battery.h"
#include "app_config.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"

static const char *TAG = "batt";
static adc_oneshot_unit_handle_t s_adc = NULL;
static adc_channel_t s_ch;
static bool s_has = false;

void battery_init(bool has_sensor) {
  s_has = has_sensor;
  if (!has_sensor) return;
  adc_oneshot_unit_init_cfg_t u = {.unit_id = ADC_UNIT_1};
  if (adc_oneshot_new_unit(&u, &s_adc) != ESP_OK) { s_has = false; return; }
  // GPIO10 -> ADC1 CH9 on S3 (verify in schematic; gracefully fail otherwise)
  s_ch = ADC_CHANNEL_9;
  adc_oneshot_chan_cfg_t c = {.bitwidth = ADC_BITWIDTH_12, .atten = ADC_ATTEN_DB_12};
  if (adc_oneshot_config_channel(s_adc, s_ch, &c) != ESP_OK) {
    ESP_LOGW(TAG, "ADC ch config fail, battery disabled");
    s_has = false;
  } else ESP_LOGI(TAG, "battery ADC on GPIO%d", BOX3_BATT_ADC_GPIO);
}
bool battery_present(void) { return s_has; }
float battery_voltage(void) {
  if (!s_has) return -1;
  int raw = 0;
  if (adc_oneshot_read(s_adc, s_ch, &raw) != ESP_OK) return -1;
  // 12-bit, 12dB ~3.3V FSR; board has 2:1 divider (verify) -> x2
  float v = (raw / 4095.0f) * 3.3f * 2.0f;
  return v;
}
int battery_percent(void) {
  float v = battery_voltage();
  if (v < 0) return -1;
  if (v >= 4.2f) return 100;
  if (v <= 3.0f) return 0;
  return (int)((v - 3.0f) / 1.2f * 100.0f);
}
