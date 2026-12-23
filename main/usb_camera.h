// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// DOCK USB-A webcam app: detects UVC camera (<=720p), MJPEG preview to LVGL,
// plus MSD/HID status. Works only on DOCK base; on SENSOR it reports "swap base".
void usb_camera_init(void);
bool usb_camera_present(void);      // UVC probed
bool usb_msd_present(void);
void usb_camera_screen(void *lv_screen); // fullscreen app: preview + status + back hint
void usb_camera_poll_1s(void);      // re-probe / update preview placeholder
