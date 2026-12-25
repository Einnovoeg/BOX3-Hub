// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "ui_menu.h"
#include "ui_theme.h"
#include "app_state.h"
#include "idle_screen.h"
#include "home_clock.h"
#include "weather.h"
#include "user_settings.h"
#include "setup_screen.h"
#include "sensors.h"
#include "ir_remote.h"
#include "battery.h"
#include "usb_host.h"
#include "usb_camera.h"
#include "nettools.h"
#include "evil_tools.h"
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
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui";
static lv_obj_t *s_scr = NULL;
static base_type_t s_base = BASE_STANDALONE;
static bool s_has_sd = false;
static int s_page = 0;

#define NUM_PAGES 3
#define TILES_PER_PAGE 12

static void on_tile(lv_event_t *e);
static void cb_home(lv_event_t *e) { (void)e; app_state_set(UI_HOME); ui_menu_show_home(); }
static void cb_drawer(lv_event_t *e) { (void)e; app_state_set(UI_MENU); ui_menu_show_drawer(); }
static void cb_idle(lv_event_t *e) { (void)e; app_state_set(UI_IDLE); ui_menu_show_idle(); }
static void cb_page(lv_event_t *e) {
  int d = (int)(intptr_t)lv_event_get_user_data(e);
  s_page = (s_page + d + NUM_PAGES) % NUM_PAGES;
  ui_menu_show_drawer();
}

extern weather_t g_wx;

typedef struct {
  const char *id;
  const char *label;
  const lv_image_dsc_t *icon;
  uint8_t page;
  uint32_t tint;
} tile_t;

static const tile_t s_tiles[] = {
  // Page 0 — HUB: daily screens.
  { "clock",    "Clock",    &ui_icon_clock,    0, UI_ACCENT },
  { "weather",  "Weather",  &ui_icon_weather,  0, UI_AMBER  },
  { "sensors",  "Sensors",  &ui_icon_sensors,  0, UI_GREEN  },
  { "radar",    "Radar",    &ui_icon_radar,    0, UI_RED    },
  { "tv",       "TV",       &ui_icon_tv,       0, UI_ACCENT },
  { "music",    "Music",    &ui_icon_music,    0, UI_GREEN  },
  { "radio",    "Radio",    &ui_icon_radio,    0, UI_AMBER  },
  { "voice",    "Voice",    &ui_icon_voice,    0, UI_ACCENT },
  { "files",    "Files",    &ui_icon_files,    0, UI_AMBER  },
  { "web",      "Web",      &ui_icon_web,      0, UI_ACCENT },
  { "wifi",     "WiFi",     &ui_icon_wifi,     0, UI_GREEN  },
  { "camera",   "Camera",   &ui_icon_camera,   0, UI_ACCENT },
  // Page 1 — TOOLS: diagnostics ported from Evil-M5Project + IR.
  { "wifiscan", "Scan WiFi", &ui_icon_wifiscan, 1, UI_ACCENT },
  { "channels", "Channels",  &ui_icon_channels, 1, UI_GREEN  },
  { "openwifi", "Open WiFi", &ui_icon_open_wifi, 1, UI_AMBER },
  { "deauth",   "Deauth",    &ui_icon_deauth,   1, UI_RED    },
  { "probe",    "Probes",    &ui_icon_probe,    1, UI_AMBER  },
  { "ble",      "Bluetooth", &ui_icon_ble,      1, UI_ACCENT },
  { "hosts",    "Hosts",     &ui_icon_hosts,    1, UI_GREEN  },
  { "portscan", "Ports",     &ui_icon_portscan, 1, UI_AMBER  },
  { "ping",     "Ping",      &ui_icon_ping,     1, UI_ACCENT },
  { "wardrive", "Wardrive",  &ui_icon_wardrive, 1, UI_AMBER  },
  { "ir",       "IR",        &ui_icon_ir,       1, UI_ACCENT },
  { "irlog",    "IR Log",    &ui_icon_irlog,    1, UI_MUTED  },
  // Page 2 — SYSTEM.
  { "usb",      "USB",      &ui_icon_usb,      2, UI_ACCENT },
  { "sysinfo",  "System",   &ui_icon_sysinfo,  2, UI_GREEN  },
  { "settings", "Setup",    &ui_icon_settings, 2, UI_AMBER  },
  { "about",    "About",    &ui_icon_skull,    2, UI_ACCENT },
  { "idle",     "Sleep",    &ui_icon_sleep,    2, UI_MUTED  },
};
#define TILE_COUNT ((int)(sizeof(s_tiles) / sizeof(s_tiles[0])))
static const char *s_page_names[NUM_PAGES] = { "HUB", "TOOLS", "SYSTEM" };

static void show_text_icon(const lv_image_dsc_t *icon, const char *title, const char *body) {
  ui_text_page(s_scr, icon, title, body, cb_drawer, NULL);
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
    show_text_icon(&ui_icon_sensors, "Sensors", buf);
    return;
  }
  snprintf(buf, sizeof(buf),
    "Room %.1fC (%.0fF)\nHum %.0f%% %s\nRadar %s (%s, %ds ago)\nBatt %d%% %.2fV %s\nSD %s\n\nI2C:\n%s",
    r->temp_c, r->temp_c * 9 / 5 + 32, r->humidity, r->valid ? "" : "(stale)",
    rd->present ? (rd->person ? "PERSON" : "clear") : "--",
    radar_enabled() ? "on" : "off", rd->secs_since_seen,
    battery_percent(), battery_voltage(), battery_present() ? "" : "(no batt)",
    s_has_sd ? "mounted" : "none", scan);
  show_text_icon(&ui_icon_sensors, "Sensor Detail", buf);
}

// ---- IR remote screen -----------------------------------------------------
// Three buttons: LEARN waits up to 8 s for a NEC frame, SEND transmits the
// saved code, CLEAR removes it from NVS. The log tail scrolls below.
static lv_obj_t *s_ir_status = NULL;
static volatile bool s_ir_busy = false;

static void ir_set_status(const char *text) {
  if (!bsp_display_lock(200)) return; // 200 ms timeout (milliseconds)
  if (s_ir_status) lv_label_set_text(s_ir_status, text);
  bsp_display_unlock();
}

static void ir_status_deleted_cb(lv_event_t *e) {
  if (lv_event_get_target(e) == s_ir_status) s_ir_status = NULL;
}

static void ir_learn_task(void *a) {
  (void)a;
  uint16_t va = 0, vc = 0;
  bool ok = ir_learn(&va, &vc, 8000);
  if (ok) {
    ir_save(va, vc);
    char m[64];
    snprintf(m, sizeof(m), "Learned 0x%04x / 0x%04x (saved)", va, vc);
    ir_set_status(m);
    notify_push("IR", m);
  } else {
    ir_set_status("No NEC code seen. Try again.");
    notify_push("IR", "Learn timeout");
  }
  s_ir_busy = false;
  vTaskDelete(NULL);
}

static void ir_learn_cb(lv_event_t *e) {
  (void)e;
  if (s_ir_busy) return;
  s_ir_busy = true;
  ir_set_status("Point remote at BOX and press a button...");
  if (xTaskCreate(ir_learn_task, "ir_learn", 4096, NULL, 5, NULL) != pdPASS) {
    s_ir_busy = false;
    ir_set_status("Learn task failed to start");
  }
}

static void ir_send_cb(lv_event_t *e) {
  (void)e;
  if (s_ir_busy) return;
  uint16_t a = 0, c = 0;
  if (!ir_load(&a, &c)) {
    ir_set_status("No saved code. Learn one first.");
    return;
  }
  char m[64];
  if (ir_send(a, c)) snprintf(m, sizeof(m), "Sent 0x%04x / 0x%04x", a, c);
  else snprintf(m, sizeof(m), "Send failed");
  ir_set_status(m);
}

static void ir_clear_cb(lv_event_t *e) {
  (void)e;
  if (s_ir_busy) return;
  ir_clear();
  ir_set_status("Code cleared");
}

static void ir_back_cb(lv_event_t *e) {
  (void)e;
  ui_menu_show_drawer();
}

static void ir_screen(void) {
  if (!ir_has_sensor()) {
    show_text_icon(&ui_icon_ir, "IR Remote",
                   "Need SENSOR base.\nTX39 RX38, 1-1.5m.\nLearn 4x ON/OFF then send.\nLog at /sdcard/ir_log.csv");
    return;
  }
  lv_obj_t *c = ui_page_begin(s_scr, &ui_icon_ir, "IR Remote", "NEC", ir_back_cb, NULL);
  lv_obj_t *lrn = ui_button(c, NULL, "LEARN", UI_ACCENT, ir_learn_cb, NULL);
  lv_obj_align(lrn, LV_ALIGN_TOP_LEFT, 4, 4);
  lv_obj_t *snd = ui_button(c, NULL, "SEND", UI_GREEN, ir_send_cb, NULL);
  lv_obj_align(snd, LV_ALIGN_TOP_LEFT, 98, 4);
  lv_obj_t *clr = ui_button(c, NULL, "CLEAR", UI_RED, ir_clear_cb, NULL);
  lv_obj_align(clr, LV_ALIGN_TOP_LEFT, 184, 4);

  uint16_t a = 0, c2 = 0;
  bool has = ir_load(&a, &c2);
  char buf[96];
  snprintf(buf, sizeof(buf), "%s 0x%04x / 0x%04x", has ? "Saved" : "No code", a, c2);
  lv_obj_t *st = ui_label(c, buf, &lv_font_montserrat_12, UI_AMBER);
  lv_label_set_long_mode(st, LV_LABEL_LONG_DOT);
  lv_obj_set_width(st, 306);
  lv_obj_align(st, LV_ALIGN_TOP_LEFT, 6, 42);
  s_ir_status = st;
  lv_obj_add_event_cb(st, ir_status_deleted_cb, LV_EVENT_DELETE, NULL);

  // Scrollable log tail from /sdcard/ir_log.csv (or /spiffs fallback).
  lv_obj_t *card = ui_card(c);
  lv_obj_set_size(card, 304, 118);
  lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 66);
  lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_AUTO);
  char log[320];
  ir_log_read(log, sizeof(log));
  lv_obj_t *lg = ui_label(card, log, &lv_font_montserrat_10, UI_MUTED);
  lv_label_set_long_mode(lg, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(lg, 284);
  lv_obj_align(lg, LV_ALIGN_TOP_LEFT, 0, 0);
}

static void on_tile(lv_event_t *e) {
  const char *id = (const char *)lv_event_get_user_data(e);
  if (!id) return;
  char buf[512];
  ESP_LOGI(TAG, "tile %s", id);
  if (!strcmp(id, "clock")) { app_state_set(UI_HOME); ui_menu_show_home(); }
  else if (!strcmp(id, "idle")) { app_state_set(UI_IDLE); ui_menu_show_idle(); }
  else if (!strcmp(id, "weather")) {
    char tmp[32], cond[128];
    weather_format(&g_wx, tmp, sizeof(tmp), cond, sizeof(cond));
    user_settings_t cfg;
    user_settings_copy(&cfg);
    const char *place = cfg.label[0] ? cfg.label : "Local";
    snprintf(buf, sizeof(buf), "%s\n%s\n%s\nUpdated %s", place, tmp, cond,
             g_wx.updated[0] ? g_wx.updated : "--");
    show_text_icon(&ui_icon_weather, "Weather", buf);
  }
  else if (!strcmp(id, "sensors")) sensor_detail();
  else if (!strcmp(id, "radar")) {
    const radar_state_t *r = radar_state();
    if (!r->present)
      show_text_icon(&ui_icon_radar, "Radar",
                     "Need SENSOR base.\nWake: approach -> HOME clock.\nSleep: 120s clear -> skull idle.");
    else {
      snprintf(buf, sizeof(buf), "Radar %s\n%s\nLast seen %ds ago\n\nWake=person->HOME\nSleep=120s->IDLE art",
               r->person ? "PERSON" : "clear", radar_enabled() ? "enabled" : "disabled", r->secs_since_seen);
      show_text_icon(&ui_icon_radar, "Radar", buf);
    }
  }
  else if (!strcmp(id, "ir")) ir_screen();
  else if (!strcmp(id, "irlog")) { char lg[480]; ir_log_read(lg, sizeof(lg)); show_text_icon(&ui_icon_irlog, "IR Log", lg); }
  else if (!strcmp(id, "usb")) { usb_host_init(); usb_list_status(buf, sizeof(buf)); show_text_icon(&ui_icon_usb, "USB Host (DOCK)", buf); }
  else if (!strcmp(id, "camera")) { bsp_display_lock(0); usb_camera_screen(s_scr); bsp_display_unlock(); }
  else if (!strcmp(id, "files")) {
    show_text_icon(&ui_icon_files, "Files",
      s_has_sd ? "/sdcard: music/ *.mjpeg ir_log.csv wardrive.csv\n/spiffs: idle_*.jpg ir_log.csv\n+ web http://box3-hub.local/"
               : "No SD.\nSENSOR base uSD<=32GB.\n/spiffs idle art + web still up.");
  }
  else if (!strcmp(id, "wifi")) wifi_setup_show_list();
  else if (!strcmp(id, "tv")) {
    if (!tv_has_episodes())
      show_text_icon(&ui_icon_tv, "TV",
                     "No .mjpeg on SD.\npython3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD\nPlays MJPEG+PCM 15fps CRT shuffle.");
    else {
      bsp_display_lock(0);
      bool ok = tv_screen(s_scr);
      bsp_display_unlock();
      if (ok) tv_play_async();
    }
  }
  else if (!strcmp(id, "voice")) {
    voice_listen_async();
    show_text_icon(&ui_icon_voice, "Voice",
                   voice_present() ? "Listening 6s...\nsay: menu/home/play/radio/tv/stop"
                                   : "No mic.\nBOOT-hold = push-to-talk (stub).");
  }
  else if (!strcmp(id, "music")) { bsp_display_lock(0); mp3_screen(s_scr); bsp_display_unlock(); }
  else if (!strcmp(id, "radio")) { bsp_display_lock(0); radio_screen(s_scr); bsp_display_unlock(); }
  else if (!strcmp(id, "web")) {
    snprintf(buf, sizeof(buf), "Web files:\n%s\nbox3-hub.local\n\n/sdcard + /spiffs browse\n/dl?f=... download\nTV/Music/IR logs included", webfs_url());
    show_text_icon(&ui_icon_web, "Web Server", buf);
  }
  else if (!strcmp(id, "settings")) setup_screen_show();
  else if (!strcmp(id, "about")) {
    show_text_icon(&ui_icon_skull, "About",
      "BOX3-Hub\nESP32-S3-BOX-3 hub firmware\n\n"
      "Author: Einnovoeg\n"
      "github.com/Einnovoeg/BOX3-Hub\n"
      "buymeacoffee.com/einnovoeg\n\n"
      "Credits:\n"
      "Evil-M5Project (MIT)\n"
      "corem5s3-tv (GPL-3.0)\n"
      "NoModem + ESP-SDR (AGPL/GPL)\n"
      "Open-Meteo, Radio Browser\n"
      "micro-mp3, LVGL, ESP-IDF, ESP-BSP\n\n"
      "AGPL-3.0-or-later");
  }
  // Evil-M5Project-derived tools
  else if (!strcmp(id, "wifiscan")) evil_wifiscan_show(s_scr);
  else if (!strcmp(id, "channels")) evil_channels_show(s_scr);
  else if (!strcmp(id, "openwifi")) evil_openwifi_show(s_scr);
  else if (!strcmp(id, "deauth")) evil_deauth_show(s_scr);
  else if (!strcmp(id, "probe")) evil_probe_show(s_scr);
  else if (!strcmp(id, "ble")) evil_ble_show(s_scr);
  else if (!strcmp(id, "hosts")) evil_hosts_show(s_scr);
  else if (!strcmp(id, "portscan")) evil_portscan_show(s_scr);
  else if (!strcmp(id, "ping")) evil_ping_show(s_scr);
  else if (!strcmp(id, "wardrive")) evil_wardrive_show(s_scr);
  else if (!strcmp(id, "sysinfo")) evil_sysinfo_show(s_scr);
}

void ui_menu_init(base_type_t base, bool has_sd) {
  s_base = base; s_has_sd = has_sd;
  bsp_display_lock(0);
  s_scr = lv_scr_act();
  ui_theme_init();
  bsp_display_unlock();
  app_state_set(UI_IDLE);
  ui_menu_show_idle();
}

void ui_menu_show_idle(void) {
  app_state_set(UI_IDLE);
  // Going to sleep stops any media that draws on the screen or holds audio.
  tv_stop();
  radio_stop();
  mp3_stop();
  bsp_display_lock(0);
  tv_close_screen(); // free the TV framebuffer after the player task stopped
  idle_screen_show(s_scr);
  // Tap anywhere -> home. The hit layer is a child, so it is removed with the
  // next lv_obj_clean() and does not stack callbacks on the screen itself.
  lv_obj_t *hit = lv_obj_create(s_scr);
  lv_obj_remove_style_all(hit);
  lv_obj_set_size(hit, UI_SCREEN_W, UI_SCREEN_H);
  lv_obj_align(hit, LV_ALIGN_CENTER, 0, 0);
  lv_obj_set_clickable(hit, true);
  lv_obj_add_event_cb(hit, cb_home, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}

void ui_menu_show_home(void) {
  app_state_set(UI_HOME);
  notify_mark_read();
  bsp_display_lock(0);
  // The home screen replaces anything on the display: stop the TV task so it
  // cannot draw into a deleted canvas, then release its framebuffer.
  tv_stop();
  tv_close_screen();
  home_clock_show(s_scr);
  lv_obj_t *m = ui_button(s_scr, &ui_icon_menu, "MENU", UI_ACCENT, cb_drawer, NULL);
  lv_obj_align(m, LV_ALIGN_BOTTOM_LEFT, 8, -8);
  lv_obj_t *n = ui_button(s_scr, &ui_icon_sleep, "SLEEP", UI_AMBER, cb_idle, NULL);
  lv_obj_align(n, LV_ALIGN_BOTTOM_RIGHT, -8, -8);
  bsp_display_unlock();
}

void ui_menu_show_drawer(void) {
  app_state_set(UI_MENU);
  bsp_display_lock(0);
  // Same as HOME: leaving the TV screen stops the video task first.
  tv_stop();
  tv_close_screen();
  lv_obj_t *c = ui_page_begin(s_scr, &ui_icon_skull, "BOX3-HUB", s_page_names[s_page], NULL, NULL);

  // 4 x 3 icon tiles per page.
  int shown = 0;
  for (int i = 0; i < TILE_COUNT; i++) {
    if (s_tiles[i].page != s_page) continue;
    int col = shown % 4, row = shown / 4;
    shown++;
    if (row >= 3) break;
    const tile_t *t = &s_tiles[i];
    lv_obj_t *b = lv_btn_create(c);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, 8 + col * 77, 2 + row * 60);
    lv_obj_set_size(b, 72, 56);
    lv_obj_set_style_bg_color(b, UI_COL(UI_SURFACE), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, UI_COL(UI_BORDER), 0);
    lv_obj_set_style_bg_color(b, UI_COL(UI_SURFACE2), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, UI_COL(t->tint), LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_scrollable(b, false);
    lv_obj_add_event_cb(b, on_tile, LV_EVENT_CLICKED, (void *)t->id);
    lv_obj_t *im = ui_icon(b, t->icon, 24, t->tint);
    lv_obj_align(im, LV_ALIGN_TOP_MID, 0, 6);
    lv_obj_t *l = ui_label(b, t->label, &lv_font_montserrat_10, UI_TEXT);
    lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -5);
  }

  // Bottom pager.
  lv_obj_t *prev = ui_button(c, &ui_icon_back, "PREV", UI_ACCENT, cb_page, (void *)(intptr_t)-1);
  lv_obj_align(prev, LV_ALIGN_TOP_LEFT, 8, 181);
  lv_obj_t *next = ui_button(c, NULL, "NEXT", UI_ACCENT, cb_page, (void *)(intptr_t)1);
  lv_obj_align(next, LV_ALIGN_TOP_RIGHT, -8, 181);
  char pg[16];
  snprintf(pg, sizeof(pg), "%d / %d", s_page + 1, NUM_PAGES);
  lv_obj_t *pl = ui_label(c, pg, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(pl, LV_ALIGN_TOP_MID, 0, 189);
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
}
