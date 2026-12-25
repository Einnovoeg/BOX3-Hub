// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
// Idle/standby art screen. Shows the spare-parts photos on SPIFFS when the
// LVGL JPG decoder is available, with a themed standby overlay and a drawn
// skull fallback so the panel is never blank. Tap anywhere -> home.
#include "idle_screen.h"
#include "ui_theme.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include <stdio.h>

static const char *TAG = "idle";
static int s_art = 0; // 0=oni, 1=skulls
static const char *paths[2] = {"S:/spiffs/idle_oni.jpg", "S:/spiffs/idle_skulls.jpg"};

void idle_screen_toggle_art(void) { s_art = 1 - s_art; }

void idle_screen_show(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  ui_screen_prepare(scr);

  // Drawn fallback underneath: a dim skull emblem in the panel border colour.
  lv_obj_t *emblem = ui_icon(scr, &ui_icon_skull, 96, UI_SURFACE2);
  lv_obj_align(emblem, LV_ALIGN_CENTER, 0, -8);

  // Photo art (needs the JPG decoder and the SPIFFS 'S:' drive mounted).
  lv_obj_t *img = lv_image_create(scr);
  lv_image_set_inner_align(img, LV_IMAGE_ALIGN_COVER);
  lv_obj_set_size(img, UI_SCREEN_W, UI_SCREEN_H);
  lv_obj_center(img);
  lv_image_set_src(img, paths[s_art]);
  ESP_LOGI(TAG, "idle art %s", paths[s_art]);
  lv_obj_move_background(emblem);
  lv_obj_move_to_index(img, 1);

  // Top tag: small product mark.
  lv_obj_t *tag = ui_label(scr, "BOX3-HUB  ·  STANDBY", &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(tag, LV_ALIGN_TOP_LEFT, 10, 8);

  // Exhale status dot, top right.
  lv_obj_t *dot = lv_obj_create(scr);
  lv_obj_remove_style_all(dot);
  lv_obj_set_size(dot, 7, 7);
  lv_obj_set_style_radius(dot, 4, 0);
  lv_obj_set_style_bg_color(dot, UI_COL(UI_ACCENT), 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  lv_obj_align(dot, LV_ALIGN_TOP_RIGHT, -10, 9);
  lv_obj_set_scrollable(dot, false);

  // Bottom veil with standby hint.
  lv_obj_t *veil = lv_obj_create(scr);
  lv_obj_remove_style_all(veil);
  lv_obj_set_size(veil, UI_SCREEN_W, 34);
  lv_obj_align(veil, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_style_bg_color(veil, UI_COL(UI_BG), 0);
  lv_obj_set_style_bg_opa(veil, LV_OPA_80, 0);
  lv_obj_set_style_border_side(veil, LV_BORDER_SIDE_TOP, 0);
  lv_obj_set_style_border_width(veil, 1, 0);
  lv_obj_set_style_border_color(veil, UI_COL(UI_BORDER), 0);
  lv_obj_set_scrollable(veil, false);

  ui_icon(scr, &ui_icon_radar, 14, UI_ACCENT);
  lv_obj_align(lv_obj_get_child(scr, -1), LV_ALIGN_BOTTOM_LEFT, 12, -10);
  lv_obj_t *cap = ui_label(scr, "approach to wake  ·  tap for home", &lv_font_montserrat_10, UI_TEXT);
  lv_obj_align(cap, LV_ALIGN_BOTTOM_LEFT, 32, -11);
}
