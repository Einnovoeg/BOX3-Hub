// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
// Home clock screen: CRT-style dashboard with big time, weather card, room
// and radar cards, and a notification ticker. MENU/SLEEP buttons are added
// by ui_menu_show_home() after this screen is drawn.
#include "home_clock.h"
#include "user_settings.h"
#include "ui_theme.h"
#include "sensors.h"
#include "battery.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include <time.h>
#include <stdio.h>

static lv_obj_t *s_time, *s_date, *s_tmp, *s_cond, *s_city, *s_base_lbl, *s_batt_img,
    *s_batt_lbl, *s_bell_img, *s_bell_lbl, *s_room_val, *s_radar_val,
    *s_radar_img, *s_sweep, *s_banner;
static weather_t s_wx = {0};
static base_type_t s_base = BASE_STANDALONE;
static int s_batt = -1, s_unread = 0;
static int s_anim_x = 0;

void home_clock_set_weather(const weather_t *w) { if (w) s_wx = *w; }
void home_clock_set_base(base_type_t b, bool has_sd, int batt_pct) { s_base = b; (void)has_sd; s_batt = batt_pct; }
void home_clock_notify_badge(int unread) { s_unread = unread; }

// Small caption above a card value ("ROOM", "RADAR").
static lv_obj_t *card_caption(lv_obj_t *card, const char *text) {
  lv_obj_t *l = ui_label(card, text, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_style_text_letter_space(l, 1, 0);
  return l;
}

void home_clock_show(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  ui_screen_prepare(scr);

  // --- top status strip (y 0..22) ----------------------------------------
  s_base_lbl = ui_label(scr, base_name(s_base), &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_pos(s_base_lbl, 10, 6);

  s_bell_img = ui_icon(scr, &ui_icon_bell, 13, s_unread > 0 ? UI_AMBER : UI_MUTED);
  lv_obj_align(s_bell_img, LV_ALIGN_TOP_RIGHT, -8, 5);
  s_bell_lbl = ui_label(scr, "0", &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(s_bell_lbl, 14);
  lv_obj_set_style_text_align(s_bell_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(s_bell_lbl, LV_ALIGN_TOP_RIGHT, -24, 6);

  s_batt_img = ui_icon(scr, &ui_icon_battery, 14, UI_GREEN);
  lv_obj_align(s_batt_img, LV_ALIGN_TOP_RIGHT, -94, 5);
  s_batt_lbl = ui_label(scr, "--", &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(s_batt_lbl, 40);
  lv_obj_set_style_text_align(s_batt_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(s_batt_lbl, LV_ALIGN_TOP_RIGHT, -46, 6);

  lv_obj_t *rule = lv_obj_create(scr);
  lv_obj_remove_style_all(rule);
  lv_obj_set_size(rule, 304, 1);
  lv_obj_set_pos(rule, 8, 23);
  lv_obj_set_style_bg_color(rule, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_bg_opa(rule, LV_OPA_60, 0);
  lv_obj_set_scrollable(rule, false);

  // --- left: big time, date, sweep line (x 0..198, y 24..114) ------------
  s_time = ui_label(scr, "--:--", &lv_font_montserrat_48, UI_TEXT);
  lv_obj_set_pos(s_time, 12, 26);

  s_date = ui_label(scr, "", &lv_font_montserrat_12, UI_ACCENT);
  lv_obj_set_pos(s_date, 14, 86);

  lv_obj_t *track = lv_obj_create(scr);
  lv_obj_remove_style_all(track);
  lv_obj_set_size(track, 178, 1);
  lv_obj_set_pos(track, 14, 108);
  lv_obj_set_style_bg_color(track, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_bg_opa(track, LV_OPA_70, 0);
  lv_obj_set_scrollable(track, false);
  s_sweep = lv_obj_create(scr);
  lv_obj_remove_style_all(s_sweep);
  lv_obj_set_size(s_sweep, 6, 6);
  lv_obj_set_pos(s_sweep, 14, 105);
  lv_obj_set_style_radius(s_sweep, 3, 0);
  lv_obj_set_style_bg_color(s_sweep, UI_COL(UI_ACCENT), 0);
  lv_obj_set_style_bg_opa(s_sweep, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(s_sweep, false);

  // --- weather card (x 204..312, y 26..114) -----------------------------
  lv_obj_t *wx = ui_card(scr);
  lv_obj_set_pos(wx, 204, 26);
  lv_obj_set_size(wx, 108, 88);
  ui_icon(wx, &ui_icon_weather, 26, UI_AMBER);
  lv_obj_align(lv_obj_get_child(wx, -1), LV_ALIGN_TOP_LEFT, 8, 8);
  s_tmp = ui_label(wx, "--", &lv_font_montserrat_28, UI_TEXT);
  lv_obj_align(s_tmp, LV_ALIGN_TOP_LEFT, 42, 4);
  s_cond = ui_label(wx, "", &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(s_cond, 94);
  lv_obj_set_style_text_align(s_cond, LV_TEXT_ALIGN_LEFT, 0);
  lv_label_set_long_mode(s_cond, LV_LABEL_LONG_DOT);
  lv_obj_align(s_cond, LV_ALIGN_TOP_LEFT, 8, 44);
  s_city = ui_label(wx, "Weather", &lv_font_montserrat_10, UI_ACCENT);
  lv_obj_set_width(s_city, 94);
  lv_label_set_long_mode(s_city, LV_LABEL_LONG_DOT);
  lv_obj_align(s_city, LV_ALIGN_TOP_LEFT, 8, 70);

  // --- room card (x 8..158, y 116..170) ---------------------------------
  lv_obj_t *room = ui_card(scr);
  lv_obj_set_pos(room, 8, 116);
  lv_obj_set_size(room, 150, 54);
  ui_icon(room, &ui_icon_sensors, 17, UI_GREEN);
  lv_obj_align(lv_obj_get_child(room, -1), LV_ALIGN_TOP_LEFT, 8, 7);
  card_caption(room, "ROOM");
  lv_obj_align(lv_obj_get_child(room, -1), LV_ALIGN_TOP_LEFT, 30, 9);
  s_room_val = ui_label(room, "--", &lv_font_montserrat_12, UI_TEXT);
  lv_obj_align(s_room_val, LV_ALIGN_TOP_LEFT, 8, 29);

  // --- radar card (x 162..312, y 116..170) ------------------------------
  lv_obj_t *rad = ui_card(scr);
  lv_obj_set_pos(rad, 162, 116);
  lv_obj_set_size(rad, 150, 54);
  s_radar_img = ui_icon(rad, &ui_icon_radar, 17, UI_MUTED);
  lv_obj_align(s_radar_img, LV_ALIGN_TOP_LEFT, 8, 7);
  card_caption(rad, "RADAR");
  lv_obj_align(lv_obj_get_child(rad, -1), LV_ALIGN_TOP_LEFT, 30, 9);
  s_radar_val = ui_label(rad, "--", &lv_font_montserrat_12, UI_MUTED);
  lv_obj_align(s_radar_val, LV_ALIGN_TOP_LEFT, 8, 29);

  // --- notification ticker (x 8..312, y 174..196) -----------------------
  lv_obj_t *tick = ui_card(scr);
  lv_obj_set_pos(tick, 8, 174);
  lv_obj_set_size(tick, 304, 22);
  lv_obj_set_style_radius(tick, 7, 0);
  ui_icon(tick, &ui_icon_bell, 12, UI_AMBER);
  lv_obj_align(lv_obj_get_child(tick, -1), LV_ALIGN_LEFT_MID, 8, 0);
  s_banner = ui_label(tick, "No notifications", &lv_font_montserrat_10, UI_TEXT);
  lv_obj_set_width(s_banner, 268);
  lv_obj_set_pos(s_banner, 26, 5);
  lv_label_set_long_mode(s_banner, LV_LABEL_LONG_SCROLL_CIRCULAR);

  home_clock_tick_1s();
}

void home_clock_tick_1s(void) {
  if (!s_time) return;
  // Location label comes from Setup and can change without a redraw.
  if (s_city) {
    user_settings_t cfg;
    user_settings_copy(&cfg);
    lv_label_set_text(s_city, cfg.label[0] ? cfg.label : "Weather");
  }
  time_t now = time(NULL);
  char b[80];
  // Before SNTP sets the clock (needs Wi-Fi), show a clear waiting state
  // instead of the 1970 epoch date.
  if (now < 1700000000) {
    lv_label_set_text(s_time, "--:--");
    lv_label_set_text(s_date, "waiting for WiFi time");
  } else {
    struct tm tmv;
    localtime_r(&now, &tmv);
    strftime(b, sizeof(b), "%H:%M", &tmv);
    lv_label_set_text(s_time, b);
    strftime(b, sizeof(b), "%a %b %d, %Y", &tmv);
    lv_label_set_text(s_date, b);
  }

  // Weather card: temperature and a trimmed condition line.
  char tmp[32], cond[128], cbuf[44];
  weather_format(&s_wx, tmp, sizeof(tmp), cond, sizeof(cond));
  lv_label_set_text(s_tmp, s_wx.valid ? tmp : "--");
  snprintf(cbuf, sizeof(cbuf), "%.40s", cond);
  lv_label_set_text(s_cond, cbuf);

  // CRT sweep marker along the track.
  s_anim_x += 7;
  if (s_anim_x > 172) s_anim_x = 0;
  lv_obj_set_pos(s_sweep, 14 + s_anim_x, 105);

  // Room card: "72F · 45%".
  const room_env_t *e = room_env();
  const radar_state_t *r = radar_state();
  if (e->present && e->valid) {
    float tf = e->temp_c * 9 / 5 + 32;
    snprintf(b, sizeof(b), "%.0fF  ·  %.0f%% RH", tf, e->humidity);
    lv_label_set_text(s_room_val, b);
  } else if (e->present) {
    lv_label_set_text(s_room_val, "reading...");
  } else {
    lv_label_set_text(s_room_val, "-- no sensor");
  }

  // Radar card: person in red, clear in green, missing in muted.
  if (r->present) {
    if (r->person) {
      lv_label_set_text(s_radar_val, "PERSON");
      lv_obj_set_style_text_color(s_radar_val, UI_COL(UI_RED), 0);
      lv_obj_set_style_image_recolor(s_radar_img, UI_COL(UI_RED), 0);
    } else {
      lv_label_set_text(s_radar_val, "clear");
      lv_obj_set_style_text_color(s_radar_val, UI_COL(UI_GREEN), 0);
      lv_obj_set_style_image_recolor(s_radar_img, UI_COL(UI_GREEN), 0);
    }
  } else {
    lv_label_set_text(s_radar_val, "-- no sensor");
    lv_obj_set_style_text_color(s_radar_val, UI_COL(UI_MUTED), 0);
    lv_obj_set_style_image_recolor(s_radar_img, UI_COL(UI_MUTED), 0);
  }

  // Status strip: base label, battery and unread count.
  lv_label_set_text(s_base_lbl, base_name(s_base));
  if (s_batt >= 0) {
    snprintf(b, sizeof(b), "%d%%", s_batt);
    lv_label_set_text(s_batt_lbl, b);
    uint32_t bc = s_batt <= 15 ? UI_RED : s_batt <= 30 ? UI_AMBER : UI_GREEN;
    lv_obj_set_style_text_color(s_batt_lbl, UI_COL(bc), 0);
    lv_obj_set_style_image_recolor(s_batt_img, UI_COL(bc), 0);
  } else {
    lv_label_set_text(s_batt_lbl, "--");
    lv_obj_set_style_text_color(s_batt_lbl, UI_COL(UI_MUTED), 0);
    lv_obj_set_style_image_recolor(s_batt_img, UI_COL(UI_MUTED), 0);
  }
  snprintf(b, sizeof(b), "%d", s_unread);
  lv_label_set_text(s_bell_lbl, b);
  lv_obj_set_style_text_color(s_bell_lbl, UI_COL(s_unread > 0 ? UI_AMBER : UI_MUTED), 0);
  lv_obj_set_style_image_recolor(s_bell_img, UI_COL(s_unread > 0 ? UI_AMBER : UI_MUTED), 0);

  // Ticker: latest notification body, or a quiet placeholder.
  char tt[3][48], bb[3][96];
  int k = notify_latest(tt, bb, 1);
  if (k > 0 && bb[0][0]) lv_label_set_text(s_banner, bb[0]);
  else lv_label_set_text(s_banner, "No notifications");
}
