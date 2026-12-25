// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "usb_host.h"
#include "esp_log.h"
#include "usb/usb_host.h"
#include <string.h>

static const char *TAG = "usb";
static bool s_inited = false, s_dev = false;

static void evt_task(void *a) {
  while (1) {
    uint32_t ev; esp_err_t e = usb_host_lib_handle_events(portMAX_DELAY, &ev);
    if (e != ESP_OK) continue;
    if (ev & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    if (ev & USB_HOST_LIB_EVENT_FLAGS_ALL_FREE) break;
  }
  vTaskDelete(NULL);
}

void usb_host_init(void) {
  if (s_inited) return;
  s_inited = true;
  // NOTE: ESP32-S3 shares GPIO19/20 between USB-Serial-JTAG (console) and
  // USB-OTG host. Installing the host driver drops /dev/cu.usbmodem*, so we
  // only get here lazily from the USB/Camera screen, never at boot.
  usb_host_config_t hc = {.skip_phy_setup = false, .intr_flags = ESP_INTR_FLAG_LEVEL1};
  if (usb_host_install(&hc) != ESP_OK) { ESP_LOGW(TAG, "usb_host_install fail"); return; }
  xTaskCreate(evt_task, "usb_evt", 4096, NULL, 5, NULL);
  ESP_LOGI(TAG, "USB host stack started (DOCK USB-A). Plug MSD/HID/UVC<=720p.");
  // Phase 2: add usb_host_class_msc + hid_host listeners; UVC via esp-uvc.
}

bool usb_device_connected(void) { return s_dev; }
bool usb_msd_mounted(void) { return false; }
void usb_list_status(char *buf, int n) {
  snprintf(buf, n, s_dev ? "USB device attached" : "DOCK USB-A ready.\nPlug MSD / HID kbd/mouse\nor UVC cam (<=720p).\n\nMSD/HID enumeration\nlands in phase 2.");
}
