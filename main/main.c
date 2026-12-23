// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "nvs_flash.h"
#include "esp_timer.h"
#include "iot_button.h"

#include "bsp/esp-box-3.h"
#include "app_config.h"
#include "base_detect.h"
#include "app_state.h"
#include "home_clock.h"
#include "weather_98118.h"
#include "sensors.h"
#include "ir_remote.h"
#include "battery.h"
#include "usb_host.h"
#include "usb_camera.h"
#include "notify.h"
#include "ui_menu.h"
#include "tv_player.h"
#include "wifi_setup.h"
#include "voice_assistant.h"
#include "audio_out.h"
#include "mp3_player.h"
#include "radio.h"
#include "web_file_server.h"

static const char *TAG = "box3";
weather_t g_wx = {0};
static base_type_t s_base = BASE_STANDALONE;
static bool s_has_sd = false;
static EventGroupHandle_t s_wifi_ev;
#define WIFI_GOT_BIT BIT0

static void wifi_evt(void *a, esp_event_base_t b, int32_t id, void *d) {
  if (b == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
  else if (b == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    esp_wifi_connect();
  } else if (b == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    xEventGroupSetBits(s_wifi_ev, WIFI_GOT_BIT);
    notify_push("WiFi", "Connected, time+weather starting");
    webfs_init();
  }
}

static void wifi_init(void) {
  s_wifi_ev = xEventGroupCreate();
  esp_netif_init(); esp_event_loop_create_default();
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&c);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_evt, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_evt, NULL);
  wifi_config_t wc = {0};
  char nvs_ssid[33] = "", nvs_pass[65] = "";
  if (wifi_load_saved(nvs_ssid, sizeof(nvs_ssid), nvs_pass, sizeof(nvs_pass))) {
    strlcpy((char*)wc.sta.ssid, nvs_ssid, sizeof(wc.sta.ssid));
    strlcpy((char*)wc.sta.password, nvs_pass, sizeof(wc.sta.password));
    ESP_LOGI(TAG, "wifi from NVS: %s", nvs_ssid);
  } else {
    strlcpy((char*)wc.sta.ssid, CONFIG_BOX3_WIFI_SSID, sizeof(wc.sta.ssid));
    strlcpy((char*)wc.sta.password, CONFIG_BOX3_WIFI_PASS, sizeof(wc.sta.password));
    ESP_LOGI(TAG, "wifi from menuconfig: %s (open WiFi tile to provision)", CONFIG_BOX3_WIFI_SSID);
  }
  wc.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &wc);
  esp_wifi_start();
  ESP_LOGI(TAG, "wifi sta started");
}

static void time_init(void) {
  setenv("TZ", CONFIG_BOX3_TIMEZONE, 1); tzset();
  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_setservername(1, "time.google.com");
  esp_sntp_init();
  ESP_LOGI(TAG, "sntp + TZ %s", CONFIG_BOX3_TIMEZONE);
}

static void weather_task(void *a) {
  xEventGroupWaitBits(s_wifi_ev, WIFI_GOT_BIT, false, true, pdMS_TO_TICKS(30000));
  bool use_f = true;
#ifdef CONFIG_BOX3_WEATHER_USE_F
  use_f = true;
#else
  use_f = false;
#endif
  weather_init(use_f);
  int interval_min = CONFIG_BOX3_WEATHER_INTERVAL_MIN;
  if (interval_min < 5) interval_min = 15;
  while (1) {
    weather_t w;
    if (weather_fetch(&w)) {
      g_wx = w;
      bsp_display_lock(0);
      home_clock_set_weather(&g_wx);
      bsp_display_unlock();
      notify_push("Weather", w.desc);
    }
    vTaskDelay(pdMS_TO_TICKS(interval_min * 60 * 1000));
  }
}

static void tick_1s(void *a) {
  sensors_poll_1s();
  int bp = battery_percent();
  bsp_display_lock(0);
  home_clock_set_base(s_base, s_has_sd, bp);
  home_clock_notify_badge(notify_unread());
  bsp_display_unlock();
  ui_menu_tick_1s();
}

// Main button: IDLE->HOME->MENU->HOME. Long-press voice in phase 2.
static void on_boot_btn(void *arg, void *data) {
  ESP_LOGI(TAG, "BOOT -> advance");
  ui_menu_on_boot_button();
}

void app_main(void) {
  ESP_LOGI(TAG, "BOX3-Hub boot, zip %s", CONFIG_BOX3_ZIPCODE);
  esp_err_t r = nvs_flash_init();
  if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase(); nvs_flash_init();
  }
  notify_init();
  notify_push("BOX3-Hub", "Booting... do not hot-swap bases");

  if (bsp_i2c_init() != ESP_OK) ESP_LOGW(TAG, "i2c init failed, sensors off");
  if (bsp_spiffs_mount() != ESP_OK)
    ESP_LOGW(TAG, "spiffs mount failed, idle art falls back to pattern");

  bool has_aht = false, has_radar = false;
  s_base = base_detect(&s_has_sd, &has_aht, &has_radar);
  ESP_LOGI(TAG, "base=%s sd=%d aht=%d radar=%d", base_name(s_base), s_has_sd, has_aht, has_radar);
  char nb[64]; snprintf(nb, sizeof(nb), "Base: %s", base_name(s_base));
  notify_push("Base", nb);

  sensors_init(has_aht, has_radar);
  ir_init(has_aht);
  battery_init(s_has_sd || has_aht);
  audio_out_init();
  if (s_base == BASE_SENSOR) {
    if (bsp_sdcard_mount() != ESP_OK) ESP_LOGW(TAG, "sd mount failed");
    else s_has_sd = true;
  }
  // USB host stays OFF at boot: installing it disconnects the USB serial
  // console (shared OTG pins). It starts lazily from USB/Camera screens.
  // usb_host_init();
  // usb_camera_init();

  tv_init();
  voice_init();
  mp3_init();
  radio_init();

  lv_display_t *disp = NULL;
  // Touch (GT911 0x5D/0x14, main bus) is marginal on some units/bases: retry
  // before bsp_display_start, which aborts internally if touch is silent.
  // If this loops, suspect base seating, base power toggle, or weak USB power.
  i2c_master_bus_handle_t i2c = bsp_i2c_get_handle();
  for (int t = 0; t < 10; t++) {
    bool touch = false;
    if (i2c) {
      touch = i2c_master_probe(i2c, 0x5D, 10) == ESP_OK ||
              i2c_master_probe(i2c, 0x14, 10) == ESP_OK;
    }
    ESP_LOGI(TAG, "touch probe try %d: %s", t, touch ? "OK" : "silent");
    if (touch) break;
    vTaskDelay(pdMS_TO_TICKS(250));
  }
  disp = bsp_display_start();
  if (!disp) { ESP_LOGE(TAG, "display start failed"); return; }
  bsp_display_backlight_on(); // LCD stays dark without this
  ui_menu_init(s_base, s_has_sd); // starts in IDLE skull wallpaper

  button_handle_t btns[4] = {0}; int cnt = 0;
  if (bsp_iot_button_create(btns, &cnt, 4) == ESP_OK) {
    for (int i = 0; i < cnt; i++)
      iot_button_register_cb(btns[i], BUTTON_SINGLE_CLICK, NULL, on_boot_btn, NULL);
    ESP_LOGI(TAG, "%d buttons", cnt);
  }

  wifi_init();
  time_init();

  xTaskCreate(weather_task, "wx", 8192, NULL, 5, NULL);
  esp_timer_handle_t t;
  esp_timer_create_args_t ta = {.callback = tick_1s, .name = "tick"};
  esp_timer_create(&ta, &t);
  esp_timer_start_periodic(t, 1000000);

  notify_push("Welcome", "Skull idle. Approach for clock. BOOT for menu.");
  if (!has_aht) notify_push("Tip", "SENSOR base + reboot enables radar wake + IR + T/H.");
  ESP_LOGI(TAG, "ready. IDLE=skull art, radar->HOME clock/wx, BOOT->MENU.");
}
