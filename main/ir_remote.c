// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "ir_remote.h"
#include "app_config.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_rx.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <time.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "ir";
static bool s_has = false;
static rmt_channel_handle_t s_tx = NULL, s_rx = NULL;

void ir_init(bool has_sensor) {
  s_has = has_sensor;
  if (!has_sensor) { ESP_LOGI(TAG, "no SENSOR base, IR disabled"); return; }
  rmt_tx_channel_config_t txc = {.gpio_num = BOX3_IR_TX_GPIO, .clk_src = RMT_CLK_SRC_DEFAULT,
                                 .resolution_hz = 1000000, .mem_block_symbols = 64, .trans_queue_depth = 4};
  if (rmt_new_tx_channel(&txc, &s_tx) == ESP_OK) {
    rmt_enable(s_tx);
    ESP_LOGI(TAG, "IR TX on GPIO%d", BOX3_IR_TX_GPIO);
  }
  rmt_rx_channel_config_t rxc = {.gpio_num = BOX3_IR_RX_GPIO, .clk_src = RMT_CLK_SRC_DEFAULT,
                                 .resolution_hz = 1000000, .mem_block_symbols = 64};
  if (rmt_new_rx_channel(&rxc, &s_rx) == ESP_OK) {
    rmt_enable(s_rx);
    ESP_LOGI(TAG, "IR RX on GPIO%d", BOX3_IR_RX_GPIO);
  }
}
bool ir_has_sensor(void) { return s_has && s_tx && s_rx; }

bool ir_learn(uint16_t *out_addr, uint16_t *out_cmd, int timeout_ms) {
  if (!ir_has_sensor()) return false;
  // Full NEC decode lands in phase 2 (parse rmt_symbol_word_t stream into addr/cmd).
  // Stub keeps UI flow testable: prompts user to hold remote + retry.
  ESP_LOGI(TAG, "IR learn: point remote at BOX, waiting %d ms...", timeout_ms);
  (void)timeout_ms;
  vTaskDelay(pdMS_TO_TICKS(200));
  ESP_LOGW(TAG, "IR learn scaffold: full NEC decoder TODO — see ir_nec_encoder example");
  (void)out_addr; (void)out_cmd;
  return false;
}

bool ir_send(uint16_t addr, uint16_t cmd) {
  if (!ir_has_sensor()) return false;
  // Phase 2: encode NEC via RMT (see IDF ir_nec_transceiver example).
  // Scaffold transmits nothing yet to avoid malformed carrier.
  ESP_LOGI(TAG, "IR send stub addr=0x%04x cmd=0x%04x (wire encoder in phase 2)", addr, cmd);
  return true;
}

#define NS "box3_ir"
bool ir_load(uint16_t *a, uint16_t *c) {
  nvs_handle_t h; uint16_t va = 0, vc = 0; size_t s = 2;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
  bool ok = nvs_get_u16(h, "addr", &va) == ESP_OK && nvs_get_u16(h, "cmd", &vc) == ESP_OK;
  nvs_close(h); (void)s;
  if (ok) { *a = va; *c = vc; }
  return ok;
}
void ir_save(uint16_t a, uint16_t c) {
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) {
    nvs_set_u16(h, "addr", a); nvs_set_u16(h, "cmd", c); nvs_commit(h); nvs_close(h);
  }
}
void ir_clear(void) {
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) == ESP_OK) { nvs_erase_all(h); nvs_commit(h); nvs_close(h); }
}

static const char *ir_log_path(void) {
  FILE *f = fopen("/sdcard/ir_log.csv", "a");
  if (f) { fclose(f); return "/sdcard/ir_log.csv"; }
  return "/spiffs/ir_log.csv";
}

void ir_log_event(const char *kind, uint16_t addr, uint16_t cmd, const char *raw) {
  FILE *f = fopen(ir_log_path(), "a");
  if (!f) return;
  time_t now = time(NULL);
  struct tm tmv; localtime_r(&now, &tmv);
  char ts[24]; strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tmv);
  fprintf(f, "%s,%s,0x%04x,0x%04x,%s\n", ts, kind ? kind : "?", addr, cmd, raw ? raw : "");
  fclose(f);
  ESP_LOGI(TAG, "IR log %s %04x/%04x", kind, addr, cmd);
}

int ir_log_read(char *buf, int n) {
  const char *cands[2] = {"/sdcard/ir_log.csv", "/spiffs/ir_log.csv"};
  for (int i = 0; i < 2; i++) {
    FILE *f = fopen(cands[i], "r");
    if (!f) continue;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    long off = sz > n - 1 ? sz - (n - 1) : 0;
    fseek(f, off, SEEK_SET);
    int r = fread(buf, 1, n - 1, f);
    buf[r] = 0;
    fclose(f);
    return r;
  }
  snprintf(buf, n, "No IR signals logged yet.\nLearn/send from IR screen.");
  return strlen(buf);
}
