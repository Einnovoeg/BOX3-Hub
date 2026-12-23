// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "home_clock.h"
#include "sensors.h"
#include "battery.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include <time.h>
#include <stdio.h>

static lv_obj_t *s_time, *s_date, *s_tmp, *s_cond, *s_status, *s_room, *s_radar, *s_anim_dot, *s_banner;
static weather_t s_wx = {0};
static base_type_t s_base = BASE_STANDALONE;
static int s_batt = -1, s_unread = 0;
static int s_anim_x = 0, s_dir = 1;

void home_clock_set_weather(const weather_t *w) { if (w) s_wx = *w; }
void home_clock_set_base(base_type_t b, bool has_sd, int batt_pct) { s_base = b; (void)has_sd; s_batt = batt_pct; }
void home_clock_notify_badge(int unread) { s_unread = unread; }

void home_clock_show(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

  s_status = lv_label_create(scr);
  lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 4);
  lv_obj_set_style_text_font(s_status, &lv_font_montserrat_12, 0);

  s_time = lv_label_create(scr);
  lv_obj_set_style_text_font(s_time, &lv_font_montserrat_48, 0);
  lv_label_set_text(s_time, "--:--");
  lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 22);

  s_date = lv_label_create(scr);
  lv_obj_set_style_text_font(s_date, &lv_font_montserrat_14, 0);
  lv_obj_align(s_date, LV_ALIGN_TOP_MID, 0, 78);

  s_anim_dot = lv_obj_create(scr);
  lv_obj_set_size(s_anim_dot, 10, 10);
  lv_obj_set_style_radius(s_anim_dot, 5, 0);
  lv_obj_set_style_bg_color(s_anim_dot, lv_palette_main(LV_PALETTE_CYAN), 0);
  lv_obj_align(s_anim_dot, LV_ALIGN_TOP_MID, -100, 100);

  s_tmp = lv_label_create(scr);
  lv_obj_set_style_text_font(s_tmp, &lv_font_montserrat_28, 0);
  lv_obj_align(s_tmp, LV_ALIGN_TOP_MID, 0, 96);

  s_cond = lv_label_create(scr);
  lv_obj_set_style_text_font(s_cond, &lv_font_montserrat_12, 0);
  lv_label_set_long_mode(s_cond, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(s_cond, 300);
  lv_obj_set_style_text_align(s_cond, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(s_cond, LV_ALIGN_TOP_MID, 0, 130);

  s_room = lv_label_create(scr);
  lv_obj_set_style_text_font(s_room, &lv_font_montserrat_12, 0);
  lv_obj_align(s_room, LV_ALIGN_TOP_MID, 0, 172);

  s_radar = lv_label_create(scr);
  lv_obj_set_style_text_font(s_radar, &lv_font_montserrat_14, 0);
  lv_obj_align(s_radar, LV_ALIGN_TOP_MID, 0, 190);

  s_banner = lv_label_create(scr);
  lv_obj_set_style_text_font(s_banner, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(s_banner, lv_palette_main(LV_PALETTE_YELLOW), 0);
  lv_label_set_long_mode(s_banner, LV_LABEL_LONG_SCROLL_CIRCULAR);
  lv_obj_set_width(s_banner, 300);
  lv_obj_align(s_banner, LV_ALIGN_BOTTOM_MID, 0, -22);

  lv_obj_t *hint = lv_label_create(scr);
  lv_label_set_text(hint, "Tap MENU  |  BOOT=back  98118 Seattle");
  lv_obj_set_style_text_font(hint, &lv_font_montserrat_10, 0);
  lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -6);

  home_clock_tick_1s();
}

void home_clock_tick_1s(void) {
  if (!s_time) return;
  time_t now = time(NULL);
  struct tm tmv; localtime_r(&now, &tmv);
  char b[64];
  strftime(b, sizeof(b), "%H:%M", &tmv);
  lv_label_set_text(s_time, b);
  strftime(b, sizeof(b), "%a %b %d, %Y  98118", &tmv);
  lv_label_set_text(s_date, b);

  char tmp[32], cond[128];
  weather_format(&s_wx, tmp, sizeof(tmp), cond, sizeof(cond));
  lv_label_set_text(s_tmp, s_wx.valid ? tmp : "--");
  lv_label_set_text(s_cond, cond);

  // animation: bouncing dot
  s_anim_x += 6 * s_dir;
  if (s_anim_x > 100 || s_anim_x < -100) s_dir = -s_dir;
  lv_obj_align(s_anim_dot, LV_ALIGN_TOP_MID, s_anim_x, 100);

  // room T/H
  const room_env_t *e = room_env();
  const radar_state_t *r = radar_state();
  if (e->present && e->valid) {
    float tf = e->temp_c * 9 / 5 + 32;
    snprintf(b, sizeof(b), "Room %.0fF / %.1fC  Hum %.0f%%", tf, e->temp_c, e->humidity);
  } else if (e->present) snprintf(b, sizeof(b), "Room sensor...");
  else snprintf(b, sizeof(b), "Room -- (need SENSOR base)");
  lv_label_set_text(s_room, b);

  if (r->present) {
    lv_label_set_text(s_radar, r->person ? "RADAR: PERSON (red)" : "RADAR: clear (gray)");
  } else lv_label_set_text(s_radar, "RADAR: -- (need SENSOR base)");

  char st[128];
  if (s_batt >= 0) snprintf(st, sizeof(st), "STA | %s | Batt %d%% | Bell(%d)", base_name(s_base), s_batt, s_unread);
  else snprintf(st, sizeof(st), "STA | %s | Batt -- | Bell(%d)", base_name(s_base), s_unread);
  lv_label_set_text(s_status, st);

  char tt[3][48], bb[3][96];
  int k = notify_latest(tt, bb, 1);
  lv_label_set_text(s_banner, k ? bb[0] : "");
}
