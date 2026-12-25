// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Web file manager: http://<box-ip>/  + mDNS box3-hub.local
// Read-only browse and download from /sdcard and /spiffs. There is no upload
// or delete endpoint. No auth by default on LAN; set CONFIG_BOX3_WEB_USER/PASS
// in menuconfig to lock it.
void webfs_init(void);
bool webfs_started(void);
const char *webfs_url(void); // e.g. http://192.168.1.42/
