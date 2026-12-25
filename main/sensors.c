// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "sensors.h"
#include "app_config.h"
#include "base_detect.h"
#include "bsp/esp-box-3.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "sensors";
static room_env_t s_env = {0};
static radar_state_t s_radar = {0};
static bool s_radar_en = true;
static int64_t s_last_seen_us = 0;
static i2c_master_dev_handle_t s_aht = NULL;

// Minimal AHT30 read (no calibration dance): wake, trigger, read.
// If it fails we mark absent so UI hides room T/H instead of crashing.
static bool aht30_read(float *t, float *h) {
  if (!s_aht) return false;
  uint8_t trig[3] = {0xAC, 0x33, 0x00};
  if (i2c_master_transmit(s_aht, trig, 3, 100) != ESP_OK) return false;
  esp_rom_delay_us(90 * 1000);
  uint8_t d[6] = {0};
  if (i2c_master_receive(s_aht, d, 6, 100) != ESP_OK) return false;
  if (d[0] & 0x80) return false; // busy
  uint32_t rh = ((uint32_t)(d[1] << 12)) | (d[2] << 4) | (d[3] >> 4);
  uint32_t tc = ((uint32_t)((d[3] & 0x0F) << 16)) | (d[4] << 8) | d[5];
  *h = rh * 100.0f / 1048576.0f;
  *t = tc * 200.0f / 1048576.0f - 50.0f;
  return (*h >= 0 && *h <= 100 && *t > -40 && *t < 120);
}

void sensors_init(bool has_aht30, bool has_radar) {
  s_env.present = has_aht30;
  s_radar.present = has_radar;
  if (has_aht30) {
    // AHT30 may live on either bus; try the probed one first, fall back to other.
    i2c_master_bus_handle_t first = bsp_i2c_get_handle();
    i2c_master_bus_handle_t second = NULL;
    int dock_port = (BSP_I2C_NUM == 1) ? 0 : 1;
    i2c_master_get_bus_handle(dock_port, &second);
    if (base_aht30_on_dock() && second) {
      i2c_master_bus_handle_t t = first; first = second; second = t;
    }
    i2c_master_bus_handle_t buses[2] = {first, second};
    for (int i = 0; i < 2 && !s_aht; i++) {
      if (!buses[i]) continue;
      i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                                 .device_address = BOX3_AHT30_ADDR,
                                 .scl_speed_hz = 100000};
      if (i2c_master_bus_add_device(buses[i], &dev, &s_aht) == ESP_OK) {
        ESP_LOGI(TAG, "AHT30 attached on %s bus", buses[i] == second ? "dock" : "main");
      }
    }
    if (!s_aht) {
      ESP_LOGW(TAG, "AHT30 add_device failed on both buses");
      s_env.present = false;
    }
  }
  if (has_radar) {
    gpio_config_t io = {.pin_bit_mask = 1ULL << BOX3_RADAR_OUT_GPIO,
                        .mode = GPIO_MODE_INPUT,
                        .pull_up_en = GPIO_PULLUP_DISABLE,
                        .pull_down_en = GPIO_PULLDOWN_DISABLE,
                        .intr_type = GPIO_INTR_DISABLE};
    gpio_config(&io);
    ESP_LOGI(TAG, "radar OUT on GPIO%d", BOX3_RADAR_OUT_GPIO);
  }
}

void sensors_poll_1s(void) {
  if (s_env.present) {
    float t, h;
    if (aht30_read(&t, &h)) { s_env.temp_c = t; s_env.humidity = h; s_env.valid = true; }
  }
  if (s_radar.present) {
    int lvl = gpio_get_level(BOX3_RADAR_OUT_GPIO);
    if (s_radar_en && lvl == 1) {
      if (!s_radar.person) ESP_LOGI(TAG, "radar: person detected");
      s_radar.person = true;
      s_last_seen_us = esp_timer_get_time();
      s_radar.secs_since_seen = 0;
    } else {
      int64_t dt = (esp_timer_get_time() - s_last_seen_us) / 1000000;
      s_radar.secs_since_seen = (int)dt;
      if (dt > 120) s_radar.person = false; // gray icon after 2 min, per stock fw
      if (!s_radar_en) s_radar.person = false;
    }
  }
}

const room_env_t *room_env(void) { return &s_env; }
const radar_state_t *radar_state(void) { return &s_radar; }
void radar_set_enabled(bool en) { s_radar_en = en; }
bool radar_enabled(void) { return s_radar_en; }
