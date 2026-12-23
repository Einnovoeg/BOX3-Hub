// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Web file manager: http://<box-ip>/  + mDNS box3-hub.local
// Browse/download/upload/delete /sdcard + /spiffs, view ir_log.csv,
// wardrive.csv, TV episode list, music list. No auth by default on LAN;
// set CONFIG_BOX3_WEB_USER/PASS in menuconfig to lock it.
void webfs_init(void);
bool webfs_started(void);
const char *webfs_url(void); // e.g. http://192.168.1.42/
