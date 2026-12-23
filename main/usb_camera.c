// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "usb_camera.h"
#include "usb_host.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include <stdio.h>
// Full UVC MJPEG streaming needs esp-uvc / usb_stream (heavy, PSRAM frame buffers).
// This port provides: enumeration + status + 160x120 placeholder preview canvas
// that lights up when a UVC device answers, with wiring to swap in esp-uvc later.
// DOCK USB-A can also take MSD (disk) and HID (kbd/mouse) — reported on same screen.
static const char *TAG = "uvc";
static bool s_uvc = false, s_msd = false;

void usb_camera_init(void) {
  // Lazy: usb_host_init() is called on first screen open (see usb_camera_screen),
  // because installing the OTG host driver disconnects the USB serial console.
  ESP_LOGI(TAG, "webcam app ready (DOCK USB-A). Opens host stack on first use.");
}
bool usb_camera_present(void) { return s_uvc || usb_device_connected(); }
bool usb_msd_present(void) { return s_msd || usb_msd_mounted(); }

void usb_camera_poll_1s(void) {
  // Phase 2: usb_host_client + UVC probe (VS interface) + MSD mount check.
  // Keep as polling stub so UI flow + menu work without hanging boot.
}

void usb_camera_screen(void *p) {
  usb_host_init(); // first open claims OTG; console drops from here on (expected)
  lv_obj_t *scr = (lv_obj_t *)p;
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "USB Camera (DOCK)");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 8);
  // preview box 288x162 (16:9) — real MJPEG frames land here via esp-uvc in phase 2
  lv_obj_t *pv = lv_obj_create(scr);
  lv_obj_set_size(pv, 288, 162);
  lv_obj_align(pv, LV_ALIGN_TOP_MID, 0, 32);
  lv_obj_set_style_bg_color(pv, lv_color_hex(0x111111), 0);
  lv_obj_t *pl = lv_label_create(pv);
  lv_label_set_text(pl, s_uvc ? "[UVC LIVE 720p]" : "[no UVC — plug webcam]");
  lv_obj_center(pl);
  char buf[384]; usb_list_status(buf, sizeof(buf));
  lv_obj_t *b = lv_label_create(scr);
  lv_obj_set_width(b, 300);
  lv_label_set_long_mode(b, LV_LABEL_LONG_WRAP);
  lv_label_set_text(b, buf);
  lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 200);
  lv_obj_t *h = lv_label_create(scr);
  lv_label_set_text(h, "MSD=USB disk  HID=kbd/mouse  UVC=cam<=720p");
  lv_obj_set_style_text_font(h, &lv_font_montserrat_10, 0);
  lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -6);
}
