// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// DOCK USB-A host: MSD (disk), HID (kbd/mouse), UVC camera stub.
void usb_host_init(void);          // start host stack (DOCK only shows UI if device attached)
bool usb_device_connected(void);
bool usb_msd_mounted(void);
void usb_list_status(char *buf, int n); // human-readable for UI
