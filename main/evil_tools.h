// SPDX-License-Identifier: AGPL-3.0-or-later
// Diagnostic/security tools adapted from Evil-M5Project (MIT, 7h30th3r0n3).
// Only passive and lawful diagnostics are included: no deauth, beacon spam,
// evil-twin, karma, portal, handshake capture, or other disruptive modules.
#pragma once
#include "lvgl.h"

void evil_wifiscan_show(lv_obj_t *scr);   // AP list with signal bars (wifi_scan)
void evil_channels_show(lv_obj_t *scr);   // 2.4 GHz channel histogram (channel_vis)
void evil_openwifi_show(lv_obj_t *scr);   // open/WEP AP finder (open_wifi)
void evil_deauth_show(lv_obj_t *scr);     // passive deauth/disassoc listener (hs_deauth_sniff)
void evil_probe_show(lv_obj_t *scr);      // passive probe-request counter (probe_sniff)
void evil_hosts_show(lv_obj_t *scr);      // ARP sweep of local /24 (net_scan, arpsweep)
void evil_portscan_show(lv_obj_t *scr);   // common TCP ports on the gateway (port_scan)
void evil_ping_show(lv_obj_t *scr);       // ICMP ping to the gateway (ping)
void evil_ble_show(lv_obj_t *scr);        // BLE device/beacon scan (ble_scan, beacon_scan)
void evil_wardrive_show(lv_obj_t *scr);   // scan + append /sdcard/wardrive.csv (wardriving)
void evil_sysinfo_show(lv_obj_t *scr);    // chip/heap/uptime (sysinfo)
