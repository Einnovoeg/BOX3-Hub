// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "ui_menu.h"
#include "app_state.h"
#include "idle_screen.h"
#include "home_clock.h"
#include "weather_98118.h"
#include "sensors.h"
#include "ir_remote.h"
#include "battery.h"
#include "usb_host.h"
#include "usb_camera.h"
#include "nettools.h"
#include "notify.h"
#include "tv_player.h"
#include "wifi_setup.h"
#include "voice_assistant.h"
#include "mp3_player.h"
#include "radio.h"
#include "audio_out.h"
#include "web_file_server.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui";
static lv_obj_t *s_scr = NULL;
static base_type_t s_base = BASE_STANDALONE;
static bool s_has_sd = false;

static void on_tile(lv_event_t *e);
static void cb_home(lv_event_t *e) { (void)e; app_state_set(UI_HOME); ui_menu_show_home(); }
static void cb_drawer(lv_event_t *e) { (void)e; app_state_set(UI_MENU); ui_menu_show_drawer(); }
static void cb_idle(lv_event_t *e) { (void)e; app_state_set(UI_IDLE); ui_menu_show_idle(); }
static void cb_tools(lv_event_t *e) { on_tile(e); }

extern weather_t g_wx;

static void show_text_screen(const char *title, const char *body) {
  bsp_display_lock(0);
  lv_obj_clean(s_scr);
  lv_obj_t *t = lv_label_create(s_scr);
  lv_label_set_text(t, title);
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
  lv_obj_t *b = lv_label_create(s_scr);
  lv_label_set_text(b, body);
  lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(b, 300);
  lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 36);
  lv_obj_t *back = lv_btn_create(s_scr);
  lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -10);
  lv_obj_t *bl = lv_label_create(back);
  lv_label_set_text(bl, "< MENU (BOOT)");
  lv_obj_add_event_cb(back, cb_drawer, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}

static void sensor_detail(void) {
  const room_env_t *r = room_env();
  const radar_state_t *rd = radar_state();
  char buf[640];
  char scan[160]; i2c_scan_report(scan, sizeof(scan));
  if (!r->present && !rd->present) {
    snprintf(buf, sizeof(buf),
      "No SENSOR devices.\n\nI2C scan:\n%s\nCheck: base seated?\nbase power toggle ON?\nreboot after docking.",
      scan);
    show_text_screen("Sensors", buf);
    return;
  }
  snprintf(buf, sizeof(buf),
    "Room %.1fC (%.0fF)\nHum %.0f%% %s\nRadar %s (%s, %ds ago)\nBatt %d%% %.2fV %s\nSD %s\n\nI2C:\n%s",
    r->temp_c, r->temp_c * 9 / 5 + 32, r->humidity, r->valid ? "" : "(stale)",
    rd->present ? (rd->person ? "PERSON" : "clear") : "--",
    radar_enabled() ? "on" : "off", rd->secs_since_seen,
    battery_percent(), battery_voltage(), battery_present() ? "" : "(no batt)",
    s_has_sd ? "mounted" : "none", scan);
  show_text_screen("Sensor Detail", buf);
}

static void ir_screen(void) {
  char buf[640];
  if (!ir_has_sensor()) {
    show_text_screen("IR Remote", "Need SENSOR base.\nTX39 RX38, 1-1.5m.\nLearn 4x ON/OFF then send.\nLog at /sdcard/ir_log.csv");
    return;
  }
  uint16_t a, c; bool has = ir_load(&a, &c);
  char log[320]; ir_log_read(log, sizeof(log));
  snprintf(buf, sizeof(buf), "%s 0x%04x/0x%04x\n\n--- ir_log.csv tail ---\n%s",
           has ? "Saved" : "No code", a, c, log);
  show_text_screen("IR + Logger", buf);
  // Phase 2 buttons: LEARN / SEND / CLEAR wired to ir_learn/send + ir_log_event().
}

static void net_screen(void) {
  wifi_ap_t aps[24]; int n = 0;
  nettools_wifi_scan(aps, 24, &n);
  nettools_wardrive_log(aps, n);
  char buf[640]; int o = snprintf(buf, sizeof(buf), "Lawful only. %d APs (logged):\n", n);
  for (int i = 0; i < n && i < 10 && o < 560; i++)
    o += snprintf(buf + o, sizeof(buf) - o, "%s %ddBm ch%d\n", aps[i].ssid, aps[i].rssi, aps[i].channel);
  o += snprintf(buf + o, sizeof(buf) - o, "\nPing/BLE/port-check from console.\nNo deauth/evil-twin/karma.");
  show_text_screen("Net Tools", buf);
}

static void on_tile(lv_event_t *e) {
  const char *id = (const char *)lv_event_get_user_data(e);
  if (!id) id = "net";
  char buf[512];
  ESP_LOGI(TAG, "tile %s", id);
  if (!strcmp(id, "clock")) { app_state_set(UI_HOME); ui_menu_show_home(); }
  else if (!strcmp(id, "idle")) { app_state_set(UI_IDLE); ui_menu_show_idle(); }
  else if (!strcmp(id, "weather")) {
    char tmp[32], cond[128];
    weather_format(&g_wx, tmp, sizeof(tmp), cond, sizeof(cond));
    snprintf(buf, sizeof(buf), "98118 Seattle\n%s\n%s\nUpdated %s", tmp, cond, g_wx.updated);
    show_text_screen("Weather 98118", buf);
  }
  else if (!strcmp(id, "sensors")) sensor_detail();
  else if (!strcmp(id, "radar")) {
    const radar_state_t *r = radar_state();
    if (!r->present) show_text_screen("Radar", "Need SENSOR base.\nWake: approach -> HOME clock.\nSleep: 120s clear -> skull idle.");
    else { snprintf(buf, sizeof(buf), "Radar %s\n%s\nLast seen %ds ago\n\nWake=person->HOME\nSleep=120s->IDLE art", r->person ? "PERSON" : "clear", radar_enabled() ? "enabled" : "disabled", r->secs_since_seen); show_text_screen("Radar", buf); }
  }
  else if (!strcmp(id, "ir")) ir_screen();
  else if (!strcmp(id, "irlog")) { char lg[480]; ir_log_read(lg, sizeof(lg)); show_text_screen("IR Log", lg); }
  else if (!strcmp(id, "usb")) { usb_host_init(); usb_list_status(buf, sizeof(buf)); show_text_screen("USB Host (DOCK)", buf); }
  else if (!strcmp(id, "camera")) { bsp_display_lock(0); usb_camera_screen(s_scr); bsp_display_unlock(); }
  else if (!strcmp(id, "files")) {
    show_text_screen("Files", s_has_sd ? "/sdcard: music/ *.mjpeg ir_log.csv wardrive.csv\n/spiffs: idle_*.jpg ir_log.csv\n+ web http://box3-hub.local/" : "No SD.\nSENSOR base uSD<=32GB.\n/spiffs idle art + web still up.");
  }
  else if (!strcmp(id, "net")) net_screen();
  else if (!strcmp(id, "wifi")) wifi_setup_show_list();
  else if (!strcmp(id, "tv")) {
    if (!tv_has_episodes()) show_text_screen("TV", "No .mjpeg on SD.\npython3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD\nPlays MJPEG+PCM 15fps CRT shuffle.");
    else { tv_play_async(); show_text_screen("TV", "Playing shuffled episodes.\nStatic between eps, CH OSD.\nSTOP via Voice/tile."); }
  }
  else if (!strcmp(id, "voice")) {
    voice_listen_async();
    show_text_screen("Voice", voice_present() ? "Listening 6s...\nsay: menu/home/play/radio/tv/stop" : "No mic.\nBOOT-hold = push-to-talk (stub).");
  }
  else if (!strcmp(id, "music")) { bsp_display_lock(0); mp3_screen(s_scr); bsp_display_unlock(); mp3_play_async(0); }
  else if (!strcmp(id, "radio")) { bsp_display_lock(0); radio_screen(s_scr); bsp_display_unlock(); radio_play_async(0); }
  else if (!strcmp(id, "web")) {
    snprintf(buf, sizeof(buf), "Web files:\n%s\nbox3-hub.local\n\n/sdcard + /spiffs browse\n/dl?f=... download\nTV/Music/IR logs included", webfs_url());
    show_text_screen("Web Server", buf);
  }
  else if (!strcmp(id, "settings")) {
    snprintf(buf, sizeof(buf), "ZIP %s\nTZ %s\nBase: %s SD:%d\nVol %d%% Audio:%s\nReboot after base swap!", CONFIG_BOX3_ZIPCODE, CONFIG_BOX3_TIMEZONE, base_name(s_base), s_has_sd, 70, audio_owner());
    show_text_screen("Settings", buf);
  }
  else if (!strcmp(id, "about")) {
    show_text_screen("About", "BOX3-Hub\nclock+wx98118+radar wake\nTV(M5S3 port)+voice+mp3\nradio+webfs+IRlog+UVC\nEvil *lawful-only*.");
  }
}

void ui_menu_init(base_type_t base, bool has_sd) {
  s_base = base; s_has_sd = has_sd;
  bsp_display_lock(0);
  s_scr = lv_scr_act();
  bsp_display_unlock();
  app_state_set(UI_IDLE);
  ui_menu_show_idle();
}

void ui_menu_show_idle(void) {
  app_state_set(UI_IDLE);
  bsp_display_lock(0);
  idle_screen_show(s_scr);
  // tap anywhere -> home; BOOT handled in main.c
  lv_obj_add_event_cb(s_scr, cb_home, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}

void ui_menu_show_home(void) {
  app_state_set(UI_HOME);
  notify_mark_read();
  bsp_display_lock(0);
  home_clock_show(s_scr);
  lv_obj_t *m = lv_btn_create(s_scr);
  lv_obj_align(m, LV_ALIGN_BOTTOM_LEFT, 8, -10);
  lv_obj_t *l = lv_label_create(m); lv_label_set_text(l, "MENU");
  lv_obj_add_event_cb(m, cb_drawer, LV_EVENT_CLICKED, NULL);
  lv_obj_t *n = lv_btn_create(s_scr);
  lv_obj_align(n, LV_ALIGN_BOTTOM_RIGHT, -8, -10);
  lv_obj_t *l2 = lv_label_create(n); lv_label_set_text(l2, "SLEEP");
  lv_obj_add_event_cb(n, cb_idle, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}

void ui_menu_show_drawer(void) {
  app_state_set(UI_MENU);
  bsp_display_lock(0);
  lv_obj_clean(s_scr);
  lv_obj_t *t = lv_label_create(s_scr);
  lv_label_set_text(t, "BOX3-Hub  98118");
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 4);
  static const char *ids[] = {"clock","weather","sensors","radar","ir","irlog","usb","camera","files","net","wifi","tv","voice","music","radio","web","settings","about","idle"};
  static const char *lbl[] = {"Clock","Weather","Sensors","Radar","IR","IR Log","USB","Camera","Files","Net","WiFi","TV","Voice","Music","Radio","Web","Setup","About","Sleep"};
  lv_obj_t *grid = lv_obj_create(s_scr);
  lv_obj_set_size(grid, 310, 190);
  lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 24);
  lv_obj_set_layout(grid, LV_LAYOUT_GRID);
  static int32_t col[] = {75, 75, 75, 75, LV_GRID_TEMPLATE_LAST};
  static int32_t row[] = {36, 36, 36, 36, 36, LV_GRID_TEMPLATE_LAST};
  lv_obj_set_grid_dsc_array(grid, col, row);
  lv_obj_set_style_pad_all(grid, 2, 0);
  for (int i = 0; i < 19; i++) {
    lv_obj_t *b = lv_btn_create(grid);
    lv_obj_set_grid_cell(b, LV_GRID_ALIGN_STRETCH, i % 4, 1, LV_GRID_ALIGN_STRETCH, i / 4, 1);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, lbl[i]);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, on_tile, LV_EVENT_CLICKED, (void*)ids[i]);
  }
  lv_obj_t *back = lv_btn_create(s_scr);
  lv_obj_align(back, LV_ALIGN_BOTTOM_MID, 0, -6);
  lv_obj_t *bl = lv_label_create(back); lv_label_set_text(bl, "< HOME (BOOT)");
  lv_obj_add_event_cb(back, cb_home, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}

void ui_menu_on_boot_button(void) {
  ui_state_t s = app_state_get();
  if (s == UI_IDLE) ui_menu_show_home();
  else if (s == UI_HOME) ui_menu_show_drawer();
  else ui_menu_show_home();
}

void ui_menu_tick_1s(void) {
  // radar-driven wake/sleep
  const radar_state_t *r = radar_state();
  ui_state_t before = app_state_get();
  app_state_radar_tick(r->present, r->person, r->secs_since_seen);
  ui_state_t after = app_state_get();
  if (before != after) {
    if (after == UI_IDLE) ui_menu_show_idle();
    else if (after == UI_HOME) ui_menu_show_home();
  } else if (after == UI_HOME) {
    bsp_display_lock(0);
    home_clock_tick_1s();
    bsp_display_unlock();
  }
  usb_camera_poll_1s();
}
