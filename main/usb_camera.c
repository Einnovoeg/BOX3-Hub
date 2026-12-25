// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "usb_camera.h"
#include "usb_host.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "lvgl.h"
#include "esp_log.h"
// Full UVC MJPEG streaming needs esp-uvc / usb_stream (heavy, PSRAM frame buffers).
// This port provides: enumeration + status + placeholder preview canvas
// that lights up when a UVC device answers, with wiring to swap in esp-uvc later.
// DOCK USB-A can also take MSD (disk) and HID (kbd/mouse) — reported on same screen.
static const char *TAG = "uvc";
static bool s_uvc = false, s_msd = false;

// Top-bar back button returns to the menu drawer. Without this button the
// camera page had no on-screen way out (and opening it drops USB serial).
static void camera_back_cb(lv_event_t *e) {
  (void)e;
  ESP_LOGI(TAG, "BACK -> menu drawer");
  ui_menu_show_drawer(); // also sets state to UI_MENU
}

bool usb_camera_present(void) { return s_uvc || usb_device_connected(); }
bool usb_msd_present(void) { return s_msd || usb_msd_mounted(); }

void usb_camera_screen(void *p) {
  usb_host_init(); // first open claims OTG; console drops from here on (expected)
  lv_obj_t *scr = (lv_obj_t *)p;
  // Page with top bar and BACK button; the content area is 320x210 below it.
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_camera, "Camera", "DOCK", camera_back_cb, NULL);

  // Preview box 208x117 (16:9) — real MJPEG frames land here via esp-uvc later.
  lv_obj_t *pv = lv_obj_create(c);
  lv_obj_remove_style_all(pv);
  lv_obj_set_size(pv, 208, 117);
  lv_obj_align(pv, LV_ALIGN_TOP_MID, 0, 2);
  lv_obj_set_style_bg_color(pv, lv_color_hex(0x111111), 0);
  lv_obj_set_style_bg_opa(pv, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(pv, 6, 0);
  lv_obj_set_style_border_width(pv, 1, 0);
  lv_obj_set_style_border_color(pv, UI_COL(UI_BORDER), 0);
  lv_obj_set_scrollable(pv, false);
  lv_obj_t *pl = ui_label(pv, s_uvc ? "UVC LIVE 720p" : "No UVC camera",
                          &lv_font_montserrat_12, UI_MUTED);
  lv_obj_set_width(pl, 190);
  lv_label_set_long_mode(pl, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(pl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(pl);

  // Separate status area below the preview. Keep it short so it never runs
  // into the bottom hint (the old 5-line USB dump overlapped there).
  lv_obj_t *b = ui_label(c, s_uvc ? "UVC camera detected."
                                   : "Plug a UVC camera (<=720p)",
                          &lv_font_montserrat_12, UI_TEXT);
  lv_obj_set_width(b, 300);
  lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(b, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 128);
  lv_obj_t *b2 = ui_label(c, s_uvc ? "DOCK USB-A video"
                                    : "into DOCK USB-A. MSD/HID not wired yet.",
                          &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(b2, 300);
  lv_label_set_long_mode(b2, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(b2, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(b2, LV_ALIGN_TOP_MID, 0, 148);
  lv_obj_t *h = ui_label(c, "BACK returns to menu", &lv_font_montserrat_10, UI_MUTED);
  lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -6);
}
