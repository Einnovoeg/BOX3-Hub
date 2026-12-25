// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
//
// NEC infrared remote: learn (RMT receive + decode) and send (RMT transmit
// with a 38 kHz carrier). BOX-3 SENSOR base: TX = GPIO39, RX = GPIO38.
//
// NEC frame layout on the wire (1 us RMT ticks):
//   leader  : 9000 us mark, 4500 us space
//   32 bits : 560 us mark + space; short space (560 us) = 0, long (1690 us) = 1
//             order: address low..high, then command low..high, LSB first
//   stop    : 560 us mark, then idle
// The RMT receiver stores one "symbol" per mark+space pair, so a complete
// frame is 34 symbols: leader + 32 bits + stop. A repeat frame is 2 symbols.
#include "ir_remote.h"
#include "app_config.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_rx.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_heap_caps.h"
#include <time.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "ir";
static bool s_has = false;
static rmt_channel_handle_t s_tx = NULL, s_rx = NULL;
static rmt_encoder_handle_t s_copy_enc = NULL;
static QueueHandle_t s_rx_q = NULL;
// Receive buffer: 34 symbols for a full NEC frame plus headroom for noise or
// a longer protocol frame (the decoder only accepts NEC-shaped frames).
static rmt_symbol_word_t s_rx_syms[64];
static volatile bool s_rx_armed = false; // set false from the RX-done ISR

#define NEC_LEAD_MARK 9000
#define NEC_LEAD_SPACE 4500
#define NEC_BIT_MARK 560
#define NEC_BIT_SPACE0 560
#define NEC_BIT_SPACE1 1690

// RMT symbol: mark (level 1, carrier on) followed by space (level 0).
static rmt_symbol_word_t nec_sym(uint16_t mark_us, uint16_t space_us) {
  rmt_symbol_word_t s = {0};
  s.level0 = 1; s.duration0 = mark_us;
  s.level1 = 0; s.duration1 = space_us;
  return s;
}

static bool rx_done_cb(rmt_channel_handle_t ch, const rmt_rx_done_event_data_t *edata,
                       void *user_data) {
  (void)ch;
  BaseType_t woken = pdFALSE;
  s_rx_armed = false;
  if (s_rx_q) xQueueSendFromISR(s_rx_q, edata, &woken);
  return woken == pdTRUE;
}

// Start one receive; safe to call when already armed.
static bool arm_rx(void) {
  if (!s_rx) return false;
  if (s_rx_armed) return true;
  // 1250 ns minimum rejects short noise glitches; 12 ms maximum covers the
  // 9 ms leader mark and the gap between bytes without ending early.
  rmt_receive_config_t cfg = {
    .signal_range_min_ns = 1250,
    .signal_range_max_ns = 12000000,
  };
  esp_err_t e = rmt_receive(s_rx, s_rx_syms, sizeof(s_rx_syms), &cfg);
  s_rx_armed = (e == ESP_OK);
  if (e != ESP_OK && e != ESP_ERR_INVALID_STATE)
    ESP_LOGW(TAG, "rmt_receive failed: %s", esp_err_to_name(e));
  return s_rx_armed;
}

void ir_init(bool has_sensor) {
  s_has = has_sensor;
  if (!has_sensor) { ESP_LOGI(TAG, "no SENSOR base, IR disabled"); return; }

  rmt_tx_channel_config_t txc = {
    .gpio_num = BOX3_IR_TX_GPIO, .clk_src = RMT_CLK_SRC_DEFAULT,
    .resolution_hz = 1000000, .mem_block_symbols = 64, .trans_queue_depth = 4,
  };
  if (rmt_new_tx_channel(&txc, &s_tx) == ESP_OK) {
    // 38 kHz IR carrier, 33 % duty and active-high marks.
    rmt_carrier_config_t carrier = {.frequency_hz = 38000, .duty_cycle = 0.33};
    rmt_apply_carrier(s_tx, &carrier);
    rmt_copy_encoder_config_t cc = {};
    if (rmt_new_copy_encoder(&cc, &s_copy_enc) == ESP_OK) {
      rmt_enable(s_tx);
      ESP_LOGI(TAG, "IR TX on GPIO%d", BOX3_IR_TX_GPIO);
    } else {
      ESP_LOGW(TAG, "IR copy encoder failed");
    }
  } else {
    ESP_LOGW(TAG, "IR TX channel failed");
  }

  rmt_rx_channel_config_t rxc = {
    .gpio_num = BOX3_IR_RX_GPIO, .clk_src = RMT_CLK_SRC_DEFAULT,
    .resolution_hz = 1000000, .mem_block_symbols = 64,
  };
  if (rmt_new_rx_channel(&rxc, &s_rx) == ESP_OK) {
    s_rx_q = xQueueCreate(1, sizeof(rmt_rx_done_event_data_t));
    rmt_rx_event_callbacks_t cbs = {.on_recv_done = rx_done_cb};
    if (s_rx_q && rmt_rx_register_event_callbacks(s_rx, &cbs, s_rx_q) == ESP_OK) {
      rmt_enable(s_rx);
      arm_rx(); // keep the receiver listening for the next learn request
      ESP_LOGI(TAG, "IR RX on GPIO%d", BOX3_IR_RX_GPIO);
    } else {
      ESP_LOGW(TAG, "IR RX callback setup failed");
    }
  } else {
    ESP_LOGW(TAG, "IR RX channel failed");
  }
}

bool ir_has_sensor(void) { return s_has && s_tx && s_rx && s_copy_enc && s_rx_q; }

// ---- NEC decode -----------------------------------------------------------

// True if a measured duration is within +-200 us of the NEC spec value.
static inline bool near(uint32_t got, uint32_t want) {
  return got > want - 200 && got < want + 200;
}

static bool symbol_is_bit(const rmt_symbol_word_t *s, bool *out_one) {
  if (!near(s->duration0, NEC_BIT_MARK)) return false;
  if (near(s->duration1, NEC_BIT_SPACE1)) { *out_one = true; return true; }
  if (near(s->duration1, NEC_BIT_SPACE0)) { *out_one = false; return true; }
  return false;
}

// Decode a received symbol stream into a 16-bit address and command word.
// The stream must start with the NEC leader. Address and command keep the
// complements the sender put in the high bytes, so send() can reuse them
// unchanged. Returns the number of symbols used (34 for a full frame), or 0.
static int nec_decode(const rmt_symbol_word_t *s, size_t n, uint16_t *addr, uint16_t *cmd) {
  if (n < 34) return 0;
  if (!near(s[0].duration0, NEC_LEAD_MARK) || !near(s[0].duration1, NEC_LEAD_SPACE)) return 0;
  uint16_t words[2] = {0, 0};
  for (int w = 0; w < 2; w++) {
    for (int i = 0; i < 16; i++) {
      bool one = false;
      if (!symbol_is_bit(&s[1 + w * 16 + i], &one)) return 0;
      if (one) words[w] |= (uint16_t)(1u << i);
    }
  }
  // Command high byte must be the complement of the low byte for NEC.
  if (words[1] != (uint16_t)((words[1] & 0xFF) | ((~words[1] & 0xFF) << 8))) {
    ESP_LOGW(TAG, "not NEC: cmd %04x has no complement", words[1]);
    return 0;
  }
  *addr = words[0];
  *cmd = words[1];
  return 34;
}

// Format up to 34 symbols as "d0:d1 d0:d1 ..." for the CSV log.
static void format_raw(const rmt_symbol_word_t *s, int n, char *buf, size_t cap) {
  size_t o = 0;
  buf[0] = 0;
  for (int i = 0; i < n && i < 34 && o + 16 < cap; i++) {
    int w = snprintf(buf + o, cap - o, "%s%u:%u", i ? " " : "",
                     (unsigned)s[i].duration0, (unsigned)s[i].duration1);
    if (w < 0) break;
    o += (size_t)w;
  }
}

bool ir_learn(uint16_t *out_addr, uint16_t *out_cmd, int timeout_ms) {
  if (!ir_has_sensor() || !out_addr || !out_cmd) return false;
  ESP_LOGI(TAG, "IR learn: point remote at BOX, waiting %d ms", timeout_ms);
  TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms > 0 ? timeout_ms : 5000);
  // Drop any frame that arrived before learn was pressed so the first remote
  // press after this point is the one that gets learned.
  xQueueReset(s_rx_q);
  arm_rx();
  while (1) {
    TickType_t now = xTaskGetTickCount();
    if ((int32_t)(deadline - now) <= 0) break;
    rmt_rx_done_event_data_t ev;
    if (xQueueReceive(s_rx_q, &ev, (deadline - now)) != pdTRUE) break;
    size_t n = ev.num_symbols;
    uint16_t a = 0, c = 0;
    if (nec_decode(ev.received_symbols, n, &a, &c)) {
      *out_addr = a;
      *out_cmd = c;
      char raw[512];
      format_raw(ev.received_symbols, (int)n, raw, sizeof(raw));
      ESP_LOGI(TAG, "IR learned addr=0x%04x cmd=0x%04x symbols=%u", a, c, (unsigned)n);
      ir_log_event("learn", a, c, raw);
      arm_rx(); // ready for another learn
      return true;
    }
    // Wrong protocol or a repeat frame: drop it and keep listening.
    arm_rx();
  }
  ESP_LOGW(TAG, "IR learn timeout: no NEC frame in %d ms", timeout_ms);
  arm_rx();
  return false;
}

// ---- NEC send -------------------------------------------------------------

bool ir_send(uint16_t addr, uint16_t cmd) {
  if (!ir_has_sensor()) return false;
  // Build the full 34-symbol frame; the RMT copy encoder sends it in one
  // transaction with the 38 kHz carrier already applied to the channel.
  rmt_symbol_word_t syms[34];
  syms[0] = nec_sym(NEC_LEAD_MARK, NEC_LEAD_SPACE);
  for (int i = 0; i < 16; i++)
    syms[1 + i] = nec_sym(NEC_BIT_MARK, (addr & (1u << i)) ? NEC_BIT_SPACE1 : NEC_BIT_SPACE0);
  for (int i = 0; i < 16; i++)
    syms[17 + i] = nec_sym(NEC_BIT_MARK, (cmd & (1u << i)) ? NEC_BIT_SPACE1 : NEC_BIT_SPACE0);
  // Ending mark followed by a long idle space (0x7FFF = 32767 us) so the
  // transmitter releases the line after the frame.
  syms[33] = nec_sym(NEC_BIT_MARK, 0x7FFF);

  rmt_transmit_config_t tcfg = {.loop_count = 0};
  esp_err_t e = rmt_transmit(s_tx, s_copy_enc, syms, sizeof(syms), &tcfg);
  if (e == ESP_OK) e = rmt_tx_wait_all_done(s_tx, 1000);
  if (e != ESP_OK) {
    ESP_LOGW(TAG, "IR send failed: %s", esp_err_to_name(e));
    return false;
  }
  char raw[64];
  snprintf(raw, sizeof(raw), "nec addr=%04x cmd=%04x", addr, cmd);
  ESP_LOGI(TAG, "IR sent addr=0x%04x cmd=0x%04x", addr, cmd);
  ir_log_event("send", addr, cmd, raw);
  return true;
}

// ---- NVS storage ----------------------------------------------------------

#define NS "box3_ir"
bool ir_load(uint16_t *a, uint16_t *c) {
  if (!a || !c) return false;
  nvs_handle_t h; uint16_t va = 0, vc = 0;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
  bool ok = nvs_get_u16(h, "addr", &va) == ESP_OK && nvs_get_u16(h, "cmd", &vc) == ESP_OK;
  nvs_close(h);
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

// ---- Event log ------------------------------------------------------------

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
  if (!buf || n <= 0) return 0;
  const char *cands[2] = {"/sdcard/ir_log.csv", "/spiffs/ir_log.csv"};
  for (int i = 0; i < 2; i++) {
    FILE *f = fopen(cands[i], "r");
    if (!f) continue;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    long off = sz > n - 1 ? sz - (n - 1) : 0;
    fseek(f, off, SEEK_SET);
    int r = (int)fread(buf, 1, (size_t)(n - 1), f);
    buf[r] = 0;
    fclose(f);
    return r;
  }
  snprintf(buf, (size_t)n, "No IR signals logged yet.\nLearn/send from IR screen.");
  return (int)strlen(buf);
}
