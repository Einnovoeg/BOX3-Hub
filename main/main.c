// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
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
#include "weather.h"
#include "geo.h"
#include "user_settings.h"
#include "sensors.h"
#include "ir_remote.h"
#include "battery.h"
#include "usb_host.h"
#include "usb_camera.h"
#include "notify.h"
#include "ui_menu.h"
#include "tv_player.h"
#include "wifi_setup.h"
#include "esp_system.h"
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
// Event-group bits are used instead of shared bools/handles so the event task,
// reconnect task, SNTP callback, scans and clock tick do not race each other.
#define WIFI_GOT_BIT     BIT0  // station has an IP address
#define WIFI_CREDS_BIT   BIT1  // real SSID/password configured (NVS, menuconfig or join)
#define WIFI_RETRY_BIT   BIT2  // a disconnect needs a delayed reconnect attempt
#define WIFI_PAUSED_BIT  BIT3  // scan or join is using the radio; do not reconnect
#define TIME_SYNCED_BIT  BIT4  // SNTP callback saw a time sync; handled by tick
static int s_wifi_pause_depth = 0;
static portMUX_TYPE s_wifi_pause_mux = portMUX_INITIALIZER_UNLOCKED;
// Serializes an actual esp_wifi_connect() call with pausing for a scan/join.
// Pause waits for any connect already in progress to finish before returning,
// and the reconnect task rechecks the pause bit while holding this lock.
static SemaphoreHandle_t s_wifi_op_mux = NULL;

// Pause/resume automatic reconnect around scans and joins. Calls nest, so an
// overlapping scan cannot accidentally re-enable reconnects too early.
void wifi_reconnect_pause(bool pause) {
  bool paused;
  taskENTER_CRITICAL(&s_wifi_pause_mux);
  if (pause) {
    if (s_wifi_pause_depth < 1000) s_wifi_pause_depth++;
  } else if (s_wifi_pause_depth > 0) {
    s_wifi_pause_depth--;
  }
  paused = s_wifi_pause_depth > 0;
  taskEXIT_CRITICAL(&s_wifi_pause_mux);
  if (!s_wifi_ev) return;
  if (paused) {
    xEventGroupSetBits(s_wifi_ev, WIFI_PAUSED_BIT);
    xEventGroupClearBits(s_wifi_ev, WIFI_RETRY_BIT);
    if (s_wifi_op_mux) {
      xSemaphoreTake(s_wifi_op_mux, portMAX_DELAY);
      xSemaphoreGive(s_wifi_op_mux);
    }
  } else {
    xEventGroupClearBits(s_wifi_ev, WIFI_PAUSED_BIT);
    EventBits_t b = xEventGroupGetBits(s_wifi_ev);
    if ((b & WIFI_CREDS_BIT) && !(b & WIFI_GOT_BIT))
      xEventGroupSetBits(s_wifi_ev, WIFI_RETRY_BIT);
  }
}

// Dedicated reconnect task: waits 6 s after a disconnect, then reconnects only
// if credentials exist, no IP is held, and no scan/join is paused. This replaces
// an esp_timer callback that could call esp_wifi_connect() during a scan.
static void wifi_reconnect_task(void *arg) {
  (void)arg;
  for (;;) {
    xEventGroupWaitBits(s_wifi_ev, WIFI_RETRY_BIT, pdTRUE, pdFALSE, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(6000));
    if (s_wifi_op_mux) xSemaphoreTake(s_wifi_op_mux, portMAX_DELAY);
    EventBits_t b = xEventGroupGetBits(s_wifi_ev);
    if ((b & WIFI_CREDS_BIT) && !(b & WIFI_GOT_BIT) &&
        !(b & WIFI_PAUSED_BIT) && !(b & WIFI_RETRY_BIT)) {
      ESP_LOGI(TAG, "wifi reconnect attempt");
      esp_wifi_connect();
    }
    if (s_wifi_op_mux) xSemaphoreGive(s_wifi_op_mux);
  }
}

static void wifi_evt(void *a, esp_event_base_t b, int32_t id, void *d) {
  if (b == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (xEventGroupGetBits(s_wifi_ev) & WIFI_CREDS_BIT) esp_wifi_connect();
  } else if (b == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    xEventGroupClearBits(s_wifi_ev, WIFI_GOT_BIT);
    // Do not reconnect inside the event handler or during a scan/join. The
    // reconnect task waits 6 s, which leaves the radio free for explicit scans.
    EventBits_t bits = xEventGroupGetBits(s_wifi_ev);
    if ((bits & WIFI_CREDS_BIT) && !(bits & WIFI_PAUSED_BIT))
      xEventGroupSetBits(s_wifi_ev, WIFI_RETRY_BIT);
  } else if (b == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    // Kick SNTP so the clock syncs right away after a late join or reconnect.
    esp_sntp_restart();
    xEventGroupClearBits(s_wifi_ev, WIFI_RETRY_BIT);
    xEventGroupSetBits(s_wifi_ev, WIFI_CREDS_BIT | WIFI_GOT_BIT);
    notify_push("WiFi", "Connected, time+weather starting");
    webfs_init();
  }
}

static void wifi_init(void) {
  s_wifi_ev = xEventGroupCreate();
  s_wifi_op_mux = xSemaphoreCreateMutex();
  esp_netif_init(); esp_event_loop_create_default();
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&c);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_evt, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_evt, NULL);
  wifi_config_t wc = {0};
  char nvs_ssid[33] = "", nvs_pass[65] = "";
  bool has_creds = false;
  if (wifi_load_saved(nvs_ssid, sizeof(nvs_ssid), nvs_pass, sizeof(nvs_pass))) {
    strlcpy((char*)wc.sta.ssid, nvs_ssid, sizeof(wc.sta.ssid));
    strlcpy((char*)wc.sta.password, nvs_pass, sizeof(wc.sta.password));
    has_creds = true;
    ESP_LOGI(TAG, "wifi from NVS: %s", nvs_ssid);
  } else if (CONFIG_BOX3_WIFI_SSID[0] &&
             !(strcmp(CONFIG_BOX3_WIFI_SSID, "myssid") == 0 &&
               strcmp(CONFIG_BOX3_WIFI_PASS, "mypassword") == 0)) {
    strlcpy((char*)wc.sta.ssid, CONFIG_BOX3_WIFI_SSID, sizeof(wc.sta.ssid));
    strlcpy((char*)wc.sta.password, CONFIG_BOX3_WIFI_PASS, sizeof(wc.sta.password));
    has_creds = true;
    ESP_LOGI(TAG, "wifi from menuconfig: %s", CONFIG_BOX3_WIFI_SSID);
  } else {
    ESP_LOGI(TAG, "wifi not configured; open the WiFi tile to scan and join");
  }
  wc.sta.threshold.authmode = WIFI_AUTH_OPEN; // open networks can be joined too
  esp_wifi_set_mode(WIFI_MODE_STA);
  if (has_creds) {
    esp_wifi_set_config(WIFI_IF_STA, &wc);
    xEventGroupSetBits(s_wifi_ev, WIFI_CREDS_BIT);
  }
  xTaskCreate(wifi_reconnect_task, "wifi_reconn", 4096, NULL, 4, NULL);
  esp_wifi_start();
  ESP_LOGI(TAG, "wifi sta started (creds=%d)", (int)has_creds);
}

// Runs in the lwIP SNTP path: only set a bit (no logging, mutex or UI work).
static void time_synced(struct timeval *tv) {
  (void)tv;
  if (s_wifi_ev) xEventGroupSetBits(s_wifi_ev, TIME_SYNCED_BIT);
}

static void time_init(void) {
  user_settings_apply_timezone();
  esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_set_time_sync_notification_cb(time_synced);
  esp_sntp_init();
  user_settings_t cfg;
  user_settings_copy(&cfg);
  ESP_LOGI(TAG, "sntp + TZ %s", cfg.tz);
}

static void weather_task(void *a) {
  bool use_f = true;
#ifdef CONFIG_BOX3_WEATHER_USE_F
  use_f = true;
#else
  use_f = false;
#endif
  weather_init(use_f);
  int interval_min = CONFIG_BOX3_WEATHER_INTERVAL_MIN;
  if (interval_min < 5) interval_min = 15;
  TickType_t interval_ticks = pdMS_TO_TICKS((uint32_t)interval_min * 60 * 1000);
  uint32_t last_ver = user_settings_version();
  TickType_t last_fetch = 0, last_geo = 0;
  bool have_fetched = false;
  user_settings_t init_cfg;
  user_settings_copy(&init_cfg);
  if (!init_cfg.lat[0] || !init_cfg.lon[0])
    ESP_LOGI(TAG, "weather location empty: auto-detect from network, or set in SYSTEM > Setup");

  while (1) {
    user_settings_t cfg;
    user_settings_copy(&cfg);
    bool configured = cfg.lat[0] && cfg.lon[0];
    bool wifi_up = (xEventGroupGetBits(s_wifi_ev) & WIFI_GOT_BIT) != 0;
    TickType_t now = xTaskGetTickCount();

    // No location yet: ask the IP geolocation service once every 5 minutes.
    // On success the location is saved to NVS, the UTC offset updates the
    // "auto" clock timezone, and the weather fetch below runs right away.
    if (!configured && wifi_up &&
        (last_geo == 0 || (now - last_geo) >= pdMS_TO_TICKS(300 * 1000))) {
      last_geo = now;
      geo_result_t g;
      if (geo_locate(&g)) {
        user_settings_t upd;
        user_settings_copy(&upd);
        if (!upd.lat[0] || !upd.lon[0]) {
          strlcpy(upd.lat, g.lat, sizeof(upd.lat));
          strlcpy(upd.lon, g.lon, sizeof(upd.lon));
          if (!upd.label[0] && g.city[0])
            strlcpy(upd.label, g.city, sizeof(upd.label));
          user_settings_save(&upd);
          notify_push("Weather", "Location detected from network");
        }
        user_settings_set_auto_offset(g.utc_offset_s);
        // geo_locate() validated lat/lon, so the saved location is usable now.
        configured = true;
      }
    }

    uint32_t ver = user_settings_version();
    bool changed = (ver != last_ver);
    if (changed) {
      last_ver = ver;
      if (!configured) {
        // Location cleared: drop the old reading so the card shows "off".
        memset(&g_wx, 0, sizeof(g_wx));
        g_wx.use_f = use_f;
        bsp_display_lock(portMAX_DELAY);
        home_clock_set_weather(&g_wx);
        bsp_display_unlock();
      }
    }
    now = xTaskGetTickCount();
    bool due = changed || !have_fetched || (now - last_fetch) >= interval_ticks;
    if (configured && wifi_up && due) {
      weather_t w;
      if (weather_fetch(&w)) {
        // The API reports the exact UTC offset for today (DST included).
        if (w.have_offset) user_settings_set_auto_offset(w.utc_offset_s);
        g_wx = w;
        bsp_display_lock(portMAX_DELAY);
        home_clock_set_weather(&g_wx);
        bsp_display_unlock();
        notify_push("Weather", w.desc);
      } else if (changed) {
        notify_push("Weather", "Update failed; check WiFi and location");
      }
      last_fetch = now;
      have_fetched = true;
    }
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

static void tick_1s(void *a) {
  // Handle the deferred SNTP notification in this task instead of the lwIP
  // callback, where logging or taking the notify mutex could block.
  if (s_wifi_ev && (xEventGroupGetBits(s_wifi_ev) & TIME_SYNCED_BIT)) {
    xEventGroupClearBits(s_wifi_ev, TIME_SYNCED_BIT);
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    char ts[40];
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S %Z", &tmv);
    ESP_LOGI(TAG, "time synced via SNTP: %s", ts);
    notify_push("Time", "Clock set from network time");
  }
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
  esp_err_t r = nvs_flash_init();
  if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    nvs_flash_erase(); nvs_flash_init();
  }
  user_settings_init();
  user_settings_t boot_cfg;
  user_settings_copy(&boot_cfg);
  ESP_LOGI(TAG, "BOX3-Hub boot, location label %s",
           boot_cfg.label[0] ? boot_cfg.label : "(not set)");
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
  // The hub uses much of the internal RAM (WiFi, BLE, media tasks), so the
  // stock BSP draw buffer (320 x CONFIG_BSP_LCD_DRAW_BUF_HEIGHT, 64 KB for
  // 100 lines) no longer fits in internal DMA memory and bsp_display_start()
  // fails with "Not enough memory for LVGL buffer (buf1)". Use a 20-line
  // single buffer (12.8 KB, 16-bit pixels) that stays in internal DMA RAM.
  bsp_display_cfg_t disp_cfg = {
      .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
      .buffer_size = 320 * 20,
      .double_buffer = 0,
      .flags = { .buff_dma = true, .buff_spiram = false },
  };
  disp = bsp_display_start_with_config(&disp_cfg);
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
  // tick_1s handles sensor polling, display refresh, and deferred SNTP work.
  esp_timer_create_args_t ta = {.callback = tick_1s, .name = "tick"};
  esp_timer_create(&ta, &t);
  esp_timer_start_periodic(t, 1000000);

  notify_push("Welcome", "Skull idle. Approach for clock. BOOT for menu.");
  if (!has_aht) notify_push("Tip", "SENSOR base + reboot enables radar wake + IR + T/H.");
  ESP_LOGI(TAG, "ready. IDLE=skull art, radar->HOME clock/wx, BOOT->MENU.");
}
