// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "base_detect.h"
#include "app_config.h"
#include "bsp/esp-box-3.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_check.h"

static const char *TAG = "base";
// Remembers which bus answered for AHT30 so sensors.c attaches there.
static bool s_aht_on_dock = false;
bool base_aht30_on_dock(void) { return s_aht_on_dock; }

const char *base_name(base_type_t b) {
  switch (b) {
    case BASE_DOCK: return "DOCK";
    case BASE_SENSOR: return "SENSOR";
    case BASE_EXPANSION: return "BRACKET/BREAD";
    default: return "BOX-3";
  }
}
const char *base_icon(base_type_t b) {
  switch (b) {
    case BASE_DOCK: return "\xEF\x83\xA7";       // usb-ish glyph placeholder
    case BASE_SENSOR: return "\xE2\x97\x89";     // sensor
    case BASE_EXPANSION: return "\xE2\x8A\x9E";
    default: return "\xE2\x96\xA1";
  }
}

static bool i2c_probe(i2c_master_bus_handle_t bus, uint8_t addr) {
  if (!bus) return false;
  return i2c_master_probe(bus, addr, 20) == ESP_OK;
}

// Dock bus (SDA41/SCL40) is owned by the BSP; fetch its handle by port.
static i2c_master_bus_handle_t dock_bus(void) {
  i2c_master_bus_handle_t h = NULL;
  // BSP creates main on BSP_I2C_NUM and dock on the other port (1 when main is 0).
  int dock_port = (BSP_I2C_NUM == 1) ? 0 : 1;
  if (i2c_master_get_bus_handle(dock_port, &h) != ESP_OK) return NULL;
  return h;
}

base_type_t base_detect(bool *out_has_sd, bool *out_has_aht30, bool *out_has_radar) {
  bool has_aht = false, has_sd = false, has_radar_i2c = false;
  s_aht_on_dock = false;
  i2c_master_bus_handle_t main = bsp_i2c_get_handle();
  i2c_master_bus_handle_t dock = dock_bus();
  ESP_LOGI(TAG, "buses main=%p dock=%p", main, dock);
  // AHT30 room sensor: probe BOTH buses (SENSOR base hangs off the dock bus).
  bool aht_main = i2c_probe(main, BOX3_AHT30_ADDR);
  bool aht_dock = i2c_probe(dock, BOX3_AHT30_ADDR);
  has_aht = aht_main || aht_dock;
  s_aht_on_dock = !aht_main && aht_dock;
  // Radar module MS58 sometimes exposes config I2C; OUT pin (GPIO21) is authoritative.
  has_radar_i2c = i2c_probe(main, 0x50) || i2c_probe(main, 0x57) ||
                  i2c_probe(dock, 0x50) || i2c_probe(dock, 0x57);
  ESP_LOGI(TAG, "AHT30 main=%d dock=%d radar_i2c=%d", aht_main, aht_dock, has_radar_i2c);
  // SD lives on SENSOR base (MMC 4-bit). Try mount; unmount immediately, real mount later.
  esp_err_t sd = bsp_sdcard_mount();
  if (sd == ESP_OK) {
    has_sd = true;
    bsp_sdcard_unmount();
    ESP_LOGI(TAG, "SD mount probe OK -> SENSOR likely");
  } else {
    ESP_LOGI(TAG, "SD probe fail (%s) -> no SENSOR SD", esp_err_to_name(sd));
  }
  if (out_has_sd) *out_has_sd = has_sd;
  if (out_has_aht30) *out_has_aht30 = has_aht;
  // Radar shares the SENSOR base; usable once the base is identified by ANY means
  // (AHT on either bus, or SD). No longer requires AHT+SD together.
  bool radar = has_aht || has_sd;
  if (out_has_radar) *out_has_radar = radar;

  if (has_aht || has_sd) return BASE_SENSOR;
  // Can't distinguish DOCK vs BRACKET/BREAD in software (same Pmod, DOCK adds USB-A
  // which needs host stack to enumerate). UI still offers USB Host screen.
  return BASE_STANDALONE;
}

int i2c_scan_report(char *buf, int n) {
  i2c_master_bus_handle_t buses[2] = {bsp_i2c_get_handle(), dock_bus()};
  const char *names[2] = {"M", "D"};
  int o = 0;
  for (int b = 0; b < 2; b++) {
    o += snprintf(buf + o, n - o, "%s:", names[b]);
    int found = 0;
    for (int a = 0x08; a <= 0x77 && o < n - 4; a++) {
      if (i2c_probe(buses[b], a)) { o += snprintf(buf + o, n - o, " %02X", a); found++; }
    }
    if (!found) o += snprintf(buf + o, n - o, " -");
    o += snprintf(buf + o, n - o, "\n");
  }
  ESP_LOGI(TAG, "scan:\n%s", buf);
  return o;
}
