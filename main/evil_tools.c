// SPDX-License-Identifier: AGPL-3.0-or-later
// Diagnostic/security tools adapted from Evil-M5Project
// (https://github.com/7h30th3r0n3/Evil-M5project, MIT, (c) 2023-2026
// 7h30th3r0n3). Only passive/lawful diagnostics were ported to ESP-IDF.
#include "evil_tools.h"
#include "ui_theme.h"
#include "ui_menu.h"
#include "nettools.h"
#include "ble_scan.h"
#include "bsp/esp-box-3.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_netif_net_stack.h"
#include "esp_chip_info.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "lwip/etharp.h"
#include "lwip/tcpip.h"
#include "lwip/netif.h"
#include "lwip/ip4_addr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct { lv_obj_t *content; int mode; } tool_arg_t;

static void back_cb(lv_event_t *e) {
  (void)e;
  ui_menu_show_drawer();
}

static lv_obj_t *begin_tool(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                            const char *right) {
  return ui_page_begin(scr, icon, title, right, back_cb, NULL);
}

static void show_busy(lv_obj_t *c, const char *text) {
  lv_obj_clean(c);
  lv_obj_t *im = ui_icon(c, &ui_icon_radar, 38, UI_ACCENT);
  lv_obj_align(im, LV_ALIGN_CENTER, 0, -28);
  lv_obj_t *l = ui_label(c, text, &lv_font_montserrat_12, UI_MUTED);
  lv_obj_set_width(l, 280);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, 26);
}

static void show_message(lv_obj_t *c, const lv_image_dsc_t *icon, uint32_t tint,
                         const char *text) {
  lv_obj_clean(c);
  lv_obj_t *im = ui_icon(c, icon, 38, tint);
  lv_obj_align(im, LV_ALIGN_CENTER, 0, -28);
  lv_obj_t *l = ui_label(c, text, &lv_font_montserrat_12, UI_MUTED);
  lv_obj_set_width(l, 284);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_align(l, LV_ALIGN_CENTER, 0, 28);
}

static lv_obj_t *draw_list(lv_obj_t *c) {
  lv_obj_clean(c);
  lv_obj_t *l = ui_list(c, 308, 198);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 5);
  return l;
}

static bool spawn_tool(TaskFunction_t fn, lv_obj_t *c, int mode) {
  tool_arg_t *a = calloc(1, sizeof(*a));
  if (!a) return false;
  a->content = c;
  a->mode = mode;
  if (xTaskCreate(fn, "tool", 8192, a, 5, NULL) != pdPASS) {
    free(a);
    return false;
  }
  return true;
}

static int ap_cmp(const void *a, const void *b) {
  return ((const wifi_ap_t *)b)->rssi - ((const wifi_ap_t *)a)->rssi;
}

static void add_ap_row(lv_obj_t *list, const wifi_ap_t *ap) {
  lv_obj_t *r = ui_row(list, 28);
  bool open = ap->auth == WIFI_AUTH_OPEN;
  uint32_t tint = open ? UI_GREEN : ap->auth == WIFI_AUTH_WEP ? UI_AMBER : UI_MUTED;
  ui_icon(r, open ? &ui_icon_open_wifi : &ui_icon_lock, 15, tint);
  char name[40];
  snprintf(name, sizeof(name), "%.22s", ap->hidden ? "<hidden>" : ap->ssid);
  lv_obj_t *nl = ui_label(r, name, &lv_font_montserrat_12, UI_TEXT);
  lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
  lv_obj_set_flex_grow(nl, 1);
  char ch[16];
  snprintf(ch, sizeof(ch), "ch%d", ap->channel);
  ui_label(r, ch, &lv_font_montserrat_10, UI_MUTED);
  ui_signal_bars(r, ap->rssi, 13);
  char rs[12];
  snprintf(rs, sizeof(rs), "%d", ap->rssi);
  lv_obj_t *rl = ui_label(r, rs, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(rl, 26);
  lv_obj_set_style_text_align(rl, LV_TEXT_ALIGN_RIGHT, 0);
}

// ---------------------------------------------------------------- Scan WiFi
static void wifi_scan_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  wifi_ap_t aps[48];
  int n = 0;
  nettools_wifi_scan(aps, 48, &n);
  qsort(aps, (size_t)n, sizeof(wifi_ap_t), ap_cmp);
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    lv_obj_t *l = draw_list(t->content);
    char sum[64];
    snprintf(sum, sizeof(sum), "%d APs  ·  strongest first", n);
    ui_label(l, sum, &lv_font_montserrat_10, UI_ACCENT);
    if (!n) ui_label(l, "No networks found. Is WiFi enabled?", &lv_font_montserrat_12, UI_MUTED);
    for (int i = 0; i < n && i < 40; i++) add_ap_row(l, &aps[i]);
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_wifiscan_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_wifiscan, "Scan WiFi", "LIST");
  show_busy(c, "Scanning 2.4 GHz...");
  if (!spawn_tool(wifi_scan_task, c, 0)) show_message(c, &ui_icon_wifiscan, UI_RED, "Out of memory.");
}

// ------------------------------------------------------------ Channel graph
static void draw_channel_bars(lv_obj_t *c, const int hist[14], int total) {
  lv_obj_clean(c);
  ui_icon(c, &ui_icon_channels, 18, UI_ACCENT);
  lv_obj_t *ic = lv_obj_get_child(c, -1);
  lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 8, 5);
  lv_obj_t *t = ui_label(c, "2.4 GHz APs per channel", &lv_font_montserrat_12, UI_TEXT);
  lv_obj_align(t, LV_ALIGN_TOP_LEFT, 31, 6);
  char ts[24];
  snprintf(ts, sizeof(ts), "%d APs", total);
  lv_obj_t *tr = ui_label(c, ts, &lv_font_montserrat_10, UI_AMBER);
  lv_obj_align(tr, LV_ALIGN_TOP_RIGHT, -8, 8);

  int max = 0;
  for (int ch = 1; ch <= 13; ch++) if (hist[ch] > max) max = hist[ch];
  const int baseY = 174, maxH = 130, step = 23, x0 = 12;
  for (int ch = 1; ch <= 13; ch++) {
    int h = max > 0 ? (hist[ch] * maxH) / max : 0;
    if (h < 2) h = 2;
    int x = x0 + (ch - 1) * step;
    uint32_t col = hist[ch] == 0 ? UI_BORDER : (hist[ch] == max ? UI_AMBER : UI_ACCENT);
    lv_obj_t *bar = lv_obj_create(c);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, 14, h);
    lv_obj_set_pos(bar, x, baseY - h);
    lv_obj_set_style_bg_color(bar, UI_COL(col), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(bar, 3, 0);
    lv_obj_set_scrollable(bar, false);
    char num[12];
    snprintf(num, sizeof(num), "%d", ch);
    lv_obj_t *cl = ui_label(c, num, &lv_font_montserrat_10, UI_MUTED);
    lv_obj_set_width(cl, 18);
    lv_obj_set_style_text_align(cl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(cl, x - 2, baseY + 3);
    if (hist[ch] > 0) {
      char cnt[12];
      snprintf(cnt, sizeof(cnt), "%d", hist[ch]);
      lv_obj_t *vl = ui_label(c, cnt, &lv_font_montserrat_10, UI_TEXT);
      lv_obj_set_width(vl, 18);
      lv_obj_set_style_text_align(vl, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_set_pos(vl, x - 2, baseY - h - 13);
    }
  }
  if (!total) {
    lv_obj_t *m = ui_label(c, "No APs found.", &lv_font_montserrat_12, UI_MUTED);
    lv_obj_align(m, LV_ALIGN_CENTER, 0, 20);
  }
}

static void channel_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  wifi_ap_t aps[64];
  int n = 0;
  nettools_wifi_scan(aps, 64, &n);
  int hist[14] = {0};
  for (int i = 0; i < n; i++)
    if (aps[i].channel >= 1 && aps[i].channel <= 13) hist[aps[i].channel]++;
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) draw_channel_bars(t->content, hist, n);
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_channels_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_channels, "Channels", "SCAN");
  show_busy(c, "Scanning 2.4 GHz...");
  if (!spawn_tool(channel_task, c, 0)) show_message(c, &ui_icon_channels, UI_RED, "Out of memory.");
}

// --------------------------------------------------------------- Open WiFi
static void openwifi_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  wifi_ap_t aps[48], open[48];
  int n = 0, no = 0;
  nettools_wifi_scan(aps, 48, &n);
  for (int i = 0; i < n; i++)
    if (aps[i].auth == WIFI_AUTH_OPEN || aps[i].auth == WIFI_AUTH_WEP) open[no++] = aps[i];
  qsort(open, (size_t)no, sizeof(wifi_ap_t), ap_cmp);
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    if (!no) {
      show_message(t->content, &ui_icon_open_wifi, UI_GREEN, "No open or WEP networks in range.");
    } else {
      lv_obj_t *l = draw_list(t->content);
      char sum[64];
      snprintf(sum, sizeof(sum), "%d open/WEP of %d APs  ·  own LAN only", no, n);
      ui_label(l, sum, &lv_font_montserrat_10, UI_ACCENT);
      for (int i = 0; i < no && i < 40; i++) add_ap_row(l, &open[i]);
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_openwifi_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_open_wifi, "Open WiFi", "SCAN");
  show_busy(c, "Scanning for open / WEP...");
  if (!spawn_tool(openwifi_task, c, 0)) show_message(c, &ui_icon_open_wifi, UI_RED, "Out of memory.");
}

// ------------------------------------------------------- Passive sniffer
static volatile uint32_t g_deauth = 0, g_disassoc = 0, g_beacons = 0, g_probes = 0;
static volatile uint8_t g_last_src[6];
static volatile int g_last_rssi = 0, g_last_reason = 0;
static uint32_t g_probe_hashes[64];
static volatile int g_probe_n = 0;

static void sniff_cb(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT || !buf) return;
  const wifi_promiscuous_pkt_t *p = (const wifi_promiscuous_pkt_t *)buf;
  const uint8_t *f = p->payload;
  int len = p->rx_ctrl.sig_len;
  if (len < 24) return;
  uint8_t fc0 = f[0];
  if ((fc0 & 0x0C) != 0) return; // management frames only
  uint8_t subtype = (fc0 >> 4) & 0x0F;
  if (subtype == 8) {
    g_beacons++;
  } else if (subtype == 4) { // probe request
    g_probes++;
    uint32_t h = 2166136261u;
    for (int i = 0; i < 6; i++) { h ^= f[10 + i]; h *= 16777619u; }
    if (h == 0) h = 1;
    bool seen = false;
    for (int i = 0; i < g_probe_n; i++) if (g_probe_hashes[i] == h) { seen = true; break; }
    if (!seen && g_probe_n < 64) g_probe_hashes[g_probe_n++] = h;
  } else if (subtype == 10 || subtype == 12) { // disassoc / deauth
    if (subtype == 10) g_disassoc++; else g_deauth++;
    for (int i = 0; i < 6; i++) g_last_src[i] = f[10 + i];
    g_last_reason = len >= 26 ? (f[24] | ((int)f[25] << 8)) : 0;
    g_last_rssi = p->rx_ctrl.rssi;
  }
}

static void sniff_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  bool probe_mode = t->mode != 0;
  g_deauth = g_disassoc = g_beacons = g_probes = 0;
  g_last_rssi = 0; g_last_reason = 0; g_probe_n = 0;
  memset((void *)g_last_src, 0, sizeof(g_last_src));

  uint8_t old_ch = 0;
  wifi_second_chan_t old_sc = WIFI_SECOND_CHAN_NONE;
  bool had_ch = esp_wifi_get_channel(&old_ch, &old_sc) == ESP_OK;

  wifi_promiscuous_filter_t filt = { .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT };
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(sniff_cb);
  esp_wifi_set_promiscuous(true);
  for (int i = 0; i < 34; i++) {
    esp_wifi_set_channel((uint8_t)((i % 13) + 1), WIFI_SECOND_CHAN_NONE);
    vTaskDelay(pdMS_TO_TICKS(150));
  }
  esp_wifi_set_promiscuous(false);
  esp_wifi_set_promiscuous_rx_cb(NULL);
  if (had_ch) esp_wifi_set_channel(old_ch, old_sc);

  char mac[20] = "--";
  if (g_last_src[0] || g_last_src[5]) {
    snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
             g_last_src[0], g_last_src[1], g_last_src[2],
             g_last_src[3], g_last_src[4], g_last_src[5]);
  }

  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    lv_obj_t *c = t->content;
    lv_obj_clean(c);
    if (!probe_mode) {
      uint32_t total = g_deauth + g_disassoc;
      ui_icon(c, &ui_icon_deauth, 26, total ? UI_RED : UI_GREEN);
      lv_obj_t *ic = lv_obj_get_child(c, -1);
      lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 12, 10);
      lv_obj_t *t1 = ui_label(c, "Deauth Watch", &lv_font_montserrat_14, UI_TEXT);
      lv_obj_align(t1, LV_ALIGN_TOP_LEFT, 46, 15);
      char big[32];
      snprintf(big, sizeof(big), "%u", (unsigned)total);
      lv_obj_t *b = ui_label(c, big, &lv_font_montserrat_48, total ? UI_RED : UI_TEXT);
      lv_obj_align(b, LV_ALIGN_TOP_LEFT, 14, 46);
      lv_obj_t *cap = ui_label(c, total ? "deauth / disassoc frames seen" : "no deauth frames seen",
                               &lv_font_montserrat_12, total ? UI_RED : UI_GREEN);
      lv_obj_align(cap, LV_ALIGN_TOP_LEFT, 16, 112);
      lv_obj_t *card = ui_card(c);
      lv_obj_set_size(card, 296, 66);
      lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 138);
      char s1[48], s2[64], s3[64];
      snprintf(s1, sizeof(s1), "Deauth  %u     Disassoc  %u", (unsigned)g_deauth, (unsigned)g_disassoc);
      snprintf(s2, sizeof(s2), "Last source  %s", mac);
      snprintf(s3, sizeof(s3), "Reason %d  RSSI %d dBm  ·  beacons %u",
               g_last_reason, g_last_rssi, (unsigned)g_beacons);
      lv_obj_t *l1 = ui_label(card, s1, &lv_font_montserrat_12, UI_TEXT);
      lv_obj_align(l1, LV_ALIGN_TOP_LEFT, 10, 7);
      lv_obj_t *l2 = ui_label(card, s2, &lv_font_montserrat_10, UI_MUTED);
      lv_obj_align(l2, LV_ALIGN_TOP_LEFT, 10, 28);
      lv_obj_t *l3 = ui_label(card, s3, &lv_font_montserrat_10, UI_MUTED);
      lv_obj_align(l3, LV_ALIGN_TOP_LEFT, 10, 44);
      lv_obj_t *note = ui_label(c, "Passive listen on channels 1-13 for 5 s. No frames sent.",
                                &lv_font_montserrat_10, UI_MUTED);
      lv_obj_set_width(note, 300);
      lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(note, LV_ALIGN_BOTTOM_MID, 0, -6);
    } else {
      ui_icon(c, &ui_icon_probe, 26, UI_ACCENT);
      lv_obj_t *ic = lv_obj_get_child(c, -1);
      lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 12, 10);
      lv_obj_t *t1 = ui_label(c, "Probe Watch", &lv_font_montserrat_14, UI_TEXT);
      lv_obj_align(t1, LV_ALIGN_TOP_LEFT, 46, 15);
      char big[32];
      snprintf(big, sizeof(big), "%u", (unsigned)g_probes);
      lv_obj_t *b = ui_label(c, big, &lv_font_montserrat_48, UI_ACCENT);
      lv_obj_align(b, LV_ALIGN_TOP_LEFT, 14, 46);
      char cap[64];
      snprintf(cap, sizeof(cap), "probe requests  ·  %d unique devices", g_probe_n);
      lv_obj_t *cl = ui_label(c, cap, &lv_font_montserrat_12, UI_TEXT);
      lv_obj_align(cl, LV_ALIGN_TOP_LEFT, 16, 112);
      lv_obj_t *card = ui_card(c);
      lv_obj_set_size(card, 296, 58);
      lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 142);
      char s1[64];
      snprintf(s1, sizeof(s1), "Beacons heard  %u", (unsigned)g_beacons);
      lv_obj_t *l1 = ui_label(card, s1, &lv_font_montserrat_12, UI_TEXT);
      lv_obj_align(l1, LV_ALIGN_TOP_LEFT, 10, 8);
      lv_obj_t *l2 = ui_label(card, "Only counts are kept. No MAC addresses are stored or logged.",
                              &lv_font_montserrat_10, UI_MUTED);
      lv_obj_set_width(l2, 274);
      lv_label_set_long_mode(l2, LV_LABEL_LONG_WRAP);
      lv_obj_align(l2, LV_ALIGN_TOP_LEFT, 10, 29);
      lv_obj_t *note = ui_label(c, "Passive listen on channels 1-13 for 5 s. No frames sent.",
                                &lv_font_montserrat_10, UI_MUTED);
      lv_obj_set_width(note, 300);
      lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_align(note, LV_ALIGN_BOTTOM_MID, 0, -6);
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_deauth_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_deauth, "Deauth Watch", "PASSIVE");
  show_busy(c, "Passive listen on channels 1-13...\nNo frames are sent.");
  if (!spawn_tool(sniff_task, c, 0)) show_message(c, &ui_icon_deauth, UI_RED, "Out of memory.");
}

void evil_probe_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_probe, "Probe Watch", "PASSIVE");
  show_busy(c, "Passive listen on channels 1-13...\nNo frames are sent.");
  if (!spawn_tool(sniff_task, c, 1)) show_message(c, &ui_icon_probe, UI_RED, "Out of memory.");
}

// ------------------------------------------------ local network helpers
static bool sta_ip_info(esp_netif_ip_info_t *ip) {
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  return sta && esp_netif_get_ip_info(sta, ip) == ESP_OK && ip->ip.addr != 0;
}

static bool gateway_ip(char *buf, int n) {
  esp_netif_ip_info_t ip;
  if (!sta_ip_info(&ip) || ip.gw.addr == 0) return false;
  snprintf(buf, n, IPSTR, IP2STR(&ip.gw));
  return true;
}

// --------------------------------------------------------------- Host scan
typedef struct { uint8_t ip[4]; uint8_t mac[6]; } host_t;

static void host_scan_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  host_t hosts[32];
  int nhosts = 0;
  esp_netif_ip_info_t ip;
  bool connected = sta_ip_info(&ip);
  char subnet[24] = "--";
  if (connected) {
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    struct netif *nif = sta ? (struct netif *)esp_netif_get_netif_impl(sta) : NULL;
    const uint8_t *o = (const uint8_t *)&ip.ip.addr;
    snprintf(subnet, sizeof(subnet), "%u.%u.%u.0/24", o[0], o[1], o[2]);
    for (int i = 1; i <= 254 && nhosts < 32; i++) {
      if (i == o[3]) continue; // self
      ip4_addr_t target;
      IP4_ADDR(&target, o[0], o[1], o[2], (uint8_t)i);
      if (nif) {
        LOCK_TCPIP_CORE();
        etharp_request(nif, &target);
        UNLOCK_TCPIP_CORE();
      }
      vTaskDelay(pdMS_TO_TICKS(8));
      int r = -1;
      uint8_t mac[6] = {0};
      bool have_mac = false;
      if (nif) {
        LOCK_TCPIP_CORE();
        struct eth_addr *eth = NULL;
        const ip4_addr_t *fa = NULL;
        r = etharp_find_addr(nif, &target, &eth, &fa);
        if (r >= 0 && eth) { memcpy(mac, eth->addr, 6); have_mac = true; }
        UNLOCK_TCPIP_CORE();
      }
      if (r >= 0 && have_mac) {
        hosts[nhosts].ip[0] = o[0]; hosts[nhosts].ip[1] = o[1];
        hosts[nhosts].ip[2] = o[2]; hosts[nhosts].ip[3] = (uint8_t)i;
        memcpy(hosts[nhosts].mac, mac, 6);
        nhosts++;
      }
    }
  }
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    if (!connected) {
      show_message(t->content, &ui_icon_hosts, UI_AMBER, "Not connected to WiFi.\nConnect first from WiFi.");
    } else {
      lv_obj_t *l = draw_list(t->content);
      char sum[72];
      snprintf(sum, sizeof(sum), "%d hosts  ·  %s", nhosts, subnet);
      ui_label(l, sum, &lv_font_montserrat_10, UI_ACCENT);
      if (!nhosts) ui_label(l, "No ARP replies. Some networks block client-to-client traffic.",
                            &lv_font_montserrat_12, UI_MUTED);
      for (int i = 0; i < nhosts; i++) {
        lv_obj_t *r = ui_row(l, 26);
        ui_icon(r, &ui_icon_hosts, 14, UI_GREEN);
        char ips[20], mcs[24];
        snprintf(ips, sizeof(ips), "%u.%u.%u.%u", hosts[i].ip[0], hosts[i].ip[1],
                 hosts[i].ip[2], hosts[i].ip[3]);
        snprintf(mcs, sizeof(mcs), "%02X:%02X:%02X:%02X:%02X:%02X",
                 hosts[i].mac[0], hosts[i].mac[1], hosts[i].mac[2],
                 hosts[i].mac[3], hosts[i].mac[4], hosts[i].mac[5]);
        lv_obj_t *il = ui_label(r, ips, &lv_font_montserrat_12, UI_TEXT);
        lv_obj_set_flex_grow(il, 1);
        ui_label(r, mcs, &lv_font_montserrat_10, UI_MUTED);
      }
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_hosts_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_hosts, "Host Scan", "ARP");
  show_busy(c, "ARP sweep of local /24...\nAbout 3 seconds.");
  if (!spawn_tool(host_scan_task, c, 0)) show_message(c, &ui_icon_hosts, UI_RED, "Out of memory.");
}

// --------------------------------------------------------------- Port scan
typedef struct { uint16_t port; const char *name; } port_name_t;
static const port_name_t kPorts[] = {
  {21, "FTP"}, {22, "SSH"}, {23, "Telnet"}, {25, "SMTP"}, {53, "DNS"},
  {80, "HTTP"}, {110, "POP3"}, {139, "NetBIOS"}, {143, "IMAP"}, {443, "HTTPS"},
  {445, "SMB"}, {554, "RTSP"}, {631, "IPP"}, {993, "IMAPS"}, {1883, "MQTT"},
  {3389, "RDP"}, {5000, "UPnP"}, {8000, "HTTP-Alt"}, {8080, "HTTP-Alt"},
  {8443, "HTTPS-Alt"}, {9000, "HTTP-Alt"}, {9100, "Printer"},
};
#define NPORTS ((int)(sizeof(kPorts) / sizeof(kPorts[0])))

static void portscan_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  char gw[16] = "";
  bool connected = gateway_ip(gw, sizeof(gw));
  bool open[NPORTS];
  int nopen = 0;
  for (int i = 0; i < NPORTS; i++) open[i] = false;
  if (connected) {
    for (int i = 0; i < NPORTS; i++) {
      if (nettools_tcp_check(gw, kPorts[i].port, 180)) { open[i] = true; nopen++; }
    }
  }
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    if (!connected) {
      show_message(t->content, &ui_icon_portscan, UI_AMBER, "Not connected to WiFi.\nNo gateway to scan.");
    } else {
      lv_obj_t *l = draw_list(t->content);
      char sum[80];
      snprintf(sum, sizeof(sum), "Gateway %s  ·  %d/%d open", gw, nopen, NPORTS);
      ui_label(l, sum, &lv_font_montserrat_10, UI_ACCENT);
      if (!nopen) ui_label(l, "No open ports in the common list.", &lv_font_montserrat_12, UI_MUTED);
      for (int i = 0; i < NPORTS; i++) {
        if (!open[i]) continue;
        lv_obj_t *r = ui_row(l, 26);
        ui_icon(r, &ui_icon_portscan, 14, UI_GREEN);
        char pn[24];
        snprintf(pn, sizeof(pn), "%.5s %u", kPorts[i].name, (unsigned)kPorts[i].port);
        lv_obj_t *pl = ui_label(r, pn, &lv_font_montserrat_12, UI_TEXT);
        lv_obj_set_flex_grow(pl, 1);
        ui_label(r, "open", &lv_font_montserrat_10, UI_GREEN);
      }
      lv_obj_t *note = ui_label(l, "TCP connect test on the local gateway only.", &lv_font_montserrat_10, UI_MUTED);
      (void)note;
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_portscan_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_portscan, "Port Scan", "TCP");
  show_busy(c, "Checking common ports on the gateway...");
  if (!spawn_tool(portscan_task, c, 0)) show_message(c, &ui_icon_portscan, UI_RED, "Out of memory.");
}

// -------------------------------------------------------------------- Ping
static void ping_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  char gw[16] = "";
  bool connected = gateway_ip(gw, sizeof(gw));
  int sent = 0, recv = 0, mn = -1, av = -1, mx = -1;
  bool ok = false;
  if (connected) ok = nettools_ping_host(gw, 4, &sent, &recv, &mn, &av, &mx);
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    lv_obj_t *c = t->content;
    if (!connected) {
      show_message(c, &ui_icon_ping, UI_AMBER, "Not connected to WiFi.\nNo gateway to ping.");
    } else {
      lv_obj_clean(c);
      ui_icon(c, &ui_icon_ping, 30, ok ? UI_GREEN : UI_RED);
      lv_obj_t *ic = lv_obj_get_child(c, -1);
      lv_obj_align(ic, LV_ALIGN_TOP_LEFT, 14, 14);
      char big[32];
      if (ok && av >= 0) snprintf(big, sizeof(big), "%d ms", av);
      else snprintf(big, sizeof(big), "-- ms");
      lv_obj_t *b = ui_label(c, big, &lv_font_montserrat_28, ok ? UI_TEXT : UI_RED);
      lv_obj_align(b, LV_ALIGN_TOP_LEFT, 56, 8);
      char sub[64];
      snprintf(sub, sizeof(sub), "GATEWAY %s  ·  ICMP x4", gw);
      lv_obj_t *sl = ui_label(c, sub, &lv_font_montserrat_10, UI_MUTED);
      lv_obj_align(sl, LV_ALIGN_TOP_LEFT, 57, 42);

      lv_obj_t *card = ui_card(c);
      lv_obj_set_size(card, 296, 104);
      lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 78);
      char r1[64], r2[64], r3[64];
      snprintf(r1, sizeof(r1), "Sent %d    Received %d    Loss %d%%", sent, recv,
               sent > 0 ? ((sent - recv) * 100) / sent : 100);
      snprintf(r2, sizeof(r2), "min %d ms    avg %d ms    max %d ms", mn, av, mx);
      snprintf(r3, sizeof(r3), "%s", ok ? "Gateway is reachable." : "No reply within 1 s per packet.");
      lv_obj_t *l1 = ui_label(card, r1, &lv_font_montserrat_12, UI_TEXT);
      lv_obj_align(l1, LV_ALIGN_TOP_LEFT, 12, 12);
      lv_obj_t *l2 = ui_label(card, r2, &lv_font_montserrat_12, UI_ACCENT);
      lv_obj_align(l2, LV_ALIGN_TOP_LEFT, 12, 42);
      lv_obj_t *l3 = ui_label(card, r3, &lv_font_montserrat_10, UI_MUTED);
      lv_obj_align(l3, LV_ALIGN_TOP_LEFT, 12, 74);
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_ping_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_ping, "Ping", "ICMP");
  show_busy(c, "Pinging gateway, 4 packets...");
  if (!spawn_tool(ping_task, c, 0)) show_message(c, &ui_icon_ping, UI_RED, "Out of memory.");
}

// --------------------------------------------------------------------- BLE
static void ble_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  ble_dev_t devs[24];
  int n = 0, apple = 0, eddy = 0;
  bool ok = ble_scan_run(4, devs, 24, &n, &apple, &eddy);
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    if (!ok) {
      char msg[192];
      const char *why = ble_scan_last_error();
      snprintf(msg, sizeof(msg), "Bluetooth scan could not start.\n%.80s\nTry again after WiFi settles.",
               why[0] ? why : "Unknown error");
      show_message(t->content, &ui_icon_ble, UI_RED, msg);
    } else {
      lv_obj_t *l = draw_list(t->content);
      char sum[80];
      snprintf(sum, sizeof(sum), "%d devices  ·  Apple %d  ·  Eddystone %d", n, apple, eddy);
      ui_label(l, sum, &lv_font_montserrat_10, UI_ACCENT);
      if (!n) ui_label(l, "No BLE advertisements heard.", &lv_font_montserrat_12, UI_MUTED);
      for (int i = 0; i < n && i < 20; i++) {
        lv_obj_t *r = ui_row(l, 26);
        ui_icon(r, &ui_icon_ble, 14, UI_ACCENT);
        const char *nm = devs[i].name[0] ? devs[i].name : "(unnamed)";
        lv_obj_t *nl = ui_label(r, nm, &lv_font_montserrat_12, UI_TEXT);
        lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
        lv_obj_set_flex_grow(nl, 1);
        char tag[16] = "";
        if (devs[i].eddystone) snprintf(tag, sizeof(tag), "Eddystone");
        else if (devs[i].apple) snprintf(tag, sizeof(tag), "Apple");
        else if (devs[i].company) snprintf(tag, sizeof(tag), "0x%04X", devs[i].company);
        if (tag[0]) ui_label(r, tag, &lv_font_montserrat_10, UI_AMBER);
        char ad[14];
        snprintf(ad, sizeof(ad), "%02X:%02X:%02X", devs[i].addr[2], devs[i].addr[1], devs[i].addr[0]);
        ui_label(r, ad, &lv_font_montserrat_10, UI_MUTED);
        char rs[8];
        snprintf(rs, sizeof(rs), "%d", devs[i].rssi);
        lv_obj_t *rl = ui_label(r, rs, &lv_font_montserrat_10, UI_MUTED);
        lv_obj_set_width(rl, 24);
        lv_obj_set_style_text_align(rl, LV_TEXT_ALIGN_RIGHT, 0);
      }
      lv_obj_t *note = ui_label(l, "Active scan for 4 s. Receive-only; no connections.", &lv_font_montserrat_10, UI_MUTED);
      (void)note;
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_ble_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_ble, "Bluetooth", "BLE");
  show_busy(c, "Scanning Bluetooth for 4 s...");
  if (!spawn_tool(ble_task, c, 0)) show_message(c, &ui_icon_ble, UI_RED, "Out of memory.");
}

// ---------------------------------------------------------------- Wardrive
static void wardrive_task(void *arg) {
  tool_arg_t *t = (tool_arg_t *)arg;
  wifi_ap_t aps[48];
  int n = 0;
  nettools_wifi_scan(aps, 48, &n);
  nettools_wardrive_log(aps, n);
  qsort(aps, (size_t)n, sizeof(wifi_ap_t), ap_cmp);
  FILE *f = fopen("/sdcard/wardrive.csv", "r");
  bool saved = f != NULL;
  if (f) fclose(f);
  bsp_display_lock(portMAX_DELAY);
  if (lv_obj_is_valid(t->content)) {
    lv_obj_t *l = draw_list(t->content);
    char sum[84];
    snprintf(sum, sizeof(sum), saved ? "%d APs appended to /sdcard/wardrive.csv"
                                     : "%d APs  ·  no SD card, nothing saved", n);
    ui_label(l, sum, &lv_font_montserrat_10, saved ? UI_ACCENT : UI_AMBER);
    ui_label(l, "ssid, rssi, channel", &lv_font_montserrat_10, UI_MUTED);
    for (int i = 0; i < n && i < 40; i++) {
      lv_obj_t *r = ui_row(l, 26);
      ui_icon(r, &ui_icon_wardrive, 14, UI_AMBER);
      char name[40];
      snprintf(name, sizeof(name), "%.24s", aps[i].hidden ? "<hidden>" : aps[i].ssid);
      lv_obj_t *nl = ui_label(r, name, &lv_font_montserrat_12, UI_TEXT);
      lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
      lv_obj_set_flex_grow(nl, 1);
      char rest[24];
      snprintf(rest, sizeof(rest), "ch%d  %d", aps[i].channel, aps[i].rssi);
      ui_label(r, rest, &lv_font_montserrat_10, UI_MUTED);
    }
  }
  bsp_display_unlock();
  free(t);
  vTaskDelete(NULL);
}

void evil_wardrive_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_wardrive, "Wardrive", "CSV");
  show_busy(c, "Scanning and logging to /sdcard/wardrive.csv...");
  if (!spawn_tool(wardrive_task, c, 0)) show_message(c, &ui_icon_wardrive, UI_RED, "Out of memory.");
}

// --------------------------------------------------------------- System info
static void add_kv(lv_obj_t *list, const lv_image_dsc_t *icon, const char *key, const char *val) {
  lv_obj_t *r = ui_row(list, 26);
  ui_icon(r, icon, 14, UI_MUTED);
  lv_obj_t *kl = ui_label(r, key, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(kl, 82);
  lv_obj_t *vl = ui_label(r, val, &lv_font_montserrat_12, UI_TEXT);
  lv_label_set_long_mode(vl, LV_LABEL_LONG_DOT);
  lv_obj_set_flex_grow(vl, 1);
}

void evil_sysinfo_show(lv_obj_t *scr) {
  lv_obj_t *c = begin_tool(scr, &ui_icon_sysinfo, "System Info", "INFO");
  lv_obj_t *l = draw_list(c);
  esp_chip_info_t ci;
  esp_chip_info(&ci);
  char model[40];
  const char *mname = ci.model == CHIP_ESP32S3 ? "ESP32-S3" :
                      ci.model == CHIP_ESP32 ? "ESP32" : "ESP32-other";
  snprintf(model, sizeof(model), "%s rev %d.%d", mname, ci.revision / 100, ci.revision % 100);
  char cores[24];
  snprintf(cores, sizeof(cores), "%d", ci.cores);
  char feat[72] = "";
  if (ci.features & CHIP_FEATURE_WIFI_BGN) strlcat(feat, "WiFi ", sizeof(feat));
  if (ci.features & CHIP_FEATURE_BLE) strlcat(feat, "BLE ", sizeof(feat));
  if (ci.features & CHIP_FEATURE_EMB_FLASH) strlcat(feat, "embedded-flash", sizeof(feat));
  if (!feat[0]) strlcpy(feat, "--", sizeof(feat));
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char macs[24];
  snprintf(macs, sizeof(macs), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  uint32_t flash = 0;
  if (esp_flash_get_size(NULL, &flash) != ESP_OK) flash = 0;
  char flashs[24];
  snprintf(flashs, sizeof(flashs), "%u MB", (unsigned)(flash / (1024 * 1024)));
  char heaps[24], heapm[24], up[24];
  snprintf(heaps, sizeof(heaps), "%u KB", (unsigned)(esp_get_free_heap_size() / 1024));
  snprintf(heapm, sizeof(heapm), "%u KB", (unsigned)(esp_get_minimum_free_heap_size() / 1024));
  uint64_t us = (uint64_t)esp_timer_get_time();
  snprintf(up, sizeof(up), "%u:%02u:%02u", (unsigned)(us / 3600000000ULL),
           (unsigned)((us / 60000000ULL) % 60), (unsigned)((us / 1000000ULL) % 60));
  add_kv(l, &ui_icon_sysinfo, "Chip", model);
  add_kv(l, &ui_icon_sysinfo, "Cores", cores);
  add_kv(l, &ui_icon_wifi, "Features", feat);
  add_kv(l, &ui_icon_ble, "Bluetooth", "NimBLE");
  add_kv(l, &ui_icon_about, "ESP-IDF", esp_get_idf_version());
  add_kv(l, &ui_icon_hosts, "STA MAC", macs);
  add_kv(l, &ui_icon_files, "Flash", flashs);
  add_kv(l, &ui_icon_sysinfo, "Heap free", heaps);
  add_kv(l, &ui_icon_sysinfo, "Heap min", heapm);
  add_kv(l, &ui_icon_clock, "Uptime", up);
}
