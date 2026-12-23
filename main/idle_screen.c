// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "idle_screen.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include <stdio.h>

static const char *TAG = "idle";
static int s_art = 0; // 0=oni, 1=skulls
static const char *paths[2] = {"S:/spiffs/idle_oni.jpg", "S:/spiffs/idle_skulls.jpg"};
// Note: LVGL FS letter for SPIFFS via esp_lvgl_port is "S:" when
// lv_spiffs is registered; if not registered set_src fails gracefully
// and we keep the drawn fallback below.

void idle_screen_toggle_art(void) { s_art = 1 - s_art; }

void idle_screen_show(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

  // Try photo first (LVGL image file, needs JPG decoder enabled in lv_conf).
  lv_obj_t *img = lv_image_create(scr);
  lv_image_set_inner_align(img, LV_IMAGE_ALIGN_COVER);
  lv_obj_set_size(img, 320, 240);
  lv_obj_center(img);
  // esp_lvgl_port mounts SPIFFS under 'S:'; also try 'A:' for SD.
  lv_image_set_src(img, paths[s_art]);
  if (lv_obj_is_valid(img)) {
    ESP_LOGI(TAG, "idle art %s", paths[s_art]);
  }

  // Overlay fallback / caption so screen is never blank even if decoder off:
  // dim veil + standby hint (drawn over photo, semi-transparent).
  static lv_style_t veil;
  lv_style_init(&veil);
  lv_style_set_bg_color(&veil, lv_color_black());
  lv_style_set_bg_opa(&veil, LV_OPA_40);
  lv_obj_t *v = lv_obj_create(scr);
  lv_obj_remove_style_all(v);
  lv_obj_add_style(v, &veil, 0);
  lv_obj_set_size(v, 320, 44);
  lv_obj_align(v, LV_ALIGN_BOTTOM_MID, 0, 0);

  lv_obj_t *cap = lv_label_create(scr);
  lv_label_set_text(cap, "RADAR STANDBY  |  approach to wake  |  BOOT = menu");
  lv_obj_set_style_text_font(cap, &lv_font_montserrat_10, 0);
  lv_obj_set_style_text_color(cap, lv_color_white(), 0);
  lv_obj_align(cap, LV_ALIGN_BOTTOM_MID, 0, -6);

  // If photo missing the background stays black with skull glyph:
  lv_obj_t *ghost = lv_label_create(scr);
  lv_label_set_text(ghost, "鬼");
  lv_obj_set_style_text_font(ghost, &lv_font_montserrat_48, 0);
  lv_obj_set_style_text_color(ghost, lv_color_hex(0x333333), 0);
  lv_obj_align(ghost, LV_ALIGN_CENTER, 0, -20);
  lv_obj_move_background(ghost);
  lv_obj_move_background(img);
}
