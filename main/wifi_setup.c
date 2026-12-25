// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "wifi_setup.h"
#include "ui_menu.h"
#include "notify.h"
#include "nettools.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_wifi.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static const char *TAG = "wifisetup";
#define NS "box3_wifi"

bool wifi_load_saved(char *ssid, int ssidn, char *pass, int passn) {
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
  size_t a = ssidn, b = passn;
  bool ok = nvs_get_str(h, "ssid", ssid, &a) == ESP_OK && a > 1;
  if (ok && nvs_get_str(h, "pass", pass, &b) != ESP_OK) pass[0] = 0;
  nvs_close(h);
  return ok;
}
void wifi_save(const char *ssid, const char *pass) {
  nvs_handle_t h;
  if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
  nvs_set_str(h, "ssid", ssid ? ssid : "");
  nvs_set_str(h, "pass", pass ? pass : "");
  nvs_commit(h); nvs_close(h);
  ESP_LOGI(TAG, "saved ssid=%s", ssid);
}

bool wifi_join(const char *ssid, const char *pass, int timeout_s) {
  wifi_config_t wc = {0};
  strlcpy((char *)wc.sta.ssid, ssid ? ssid : "", sizeof(wc.sta.ssid));
  strlcpy((char *)wc.sta.password, pass ? pass : "", sizeof(wc.sta.password));
  // Remember the old config so a failed attempt does not make the reconnect
  // task loop with rejected credentials.
  wifi_config_t old = {0};
  bool had_old = esp_wifi_get_config(WIFI_IF_STA, &old) == ESP_OK;
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  wifi_reconnect_pause(true);
  esp_wifi_disconnect();
  // Let the old IP clear first, or the loop below could see the previous
  // network's address and report a false success.
  for (int i = 0; i < 20 && sta; i++) {
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(sta, &ip) != ESP_OK || ip.ip.addr == 0) break;
    vTaskDelay(pdMS_TO_TICKS(50));
  }
  esp_err_t err = esp_wifi_set_mode(WIFI_MODE_STA);
  if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &wc);
  if (err == ESP_OK) err = esp_wifi_connect();
  bool ok = false;
  if (err == ESP_OK) {
    for (int i = 0; i < timeout_s * 2 && sta; i++) {
      esp_netif_ip_info_t ip;
      if (esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr != 0) {
        ok = true;
        break;
      }
      vTaskDelay(pdMS_TO_TICKS(500));
    }
  } else {
    ESP_LOGW(TAG, "join start failed: %s", esp_err_to_name(err));
  }
  if (!ok) {
    // Cancel the attempt while still paused, restore the old config, then
    // resume reconnect. This avoids racing a failed join with a retry.
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));
    if (had_old) esp_wifi_set_config(WIFI_IF_STA, &old);
  }
  wifi_reconnect_pause(false);
  return ok;
}

// ---------- UI ----------
static char s_pick_ssid[33] = "";
static lv_obj_t *s_ta = NULL, *s_title = NULL;

static void show_pass_screen(const char *ssid);
static void back_to_drawer(lv_event_t *e) { (void)e; ui_menu_show_drawer(); }
static void rescan_cb(lv_event_t *e) { (void)e; wifi_setup_show_list(); }

// Free an SSID string stored as LVGL event user data when its button is
// deleted. Click handlers only read the string, so it stays valid for the
// whole life of the button (no dangling pointer after a click).
static void free_event_data(lv_event_t *e) { free(lv_event_get_user_data(e)); }

static void on_pick(lv_event_t *e) {
  const char *ssid = (const char *)lv_event_get_user_data(e);
  if (!ssid) return;
  strlcpy(s_pick_ssid, ssid, sizeof(s_pick_ssid));
  show_pass_screen(s_pick_ssid);
}

static void scan_task(void *scr_ptr) {
  lv_obj_t *scr = (lv_obj_t *)scr_ptr;
  wifi_ap_t aps[40]; int n = 0;
  nettools_wifi_scan(aps, 40, &n); // blocks a few seconds, dedupes by scan
  bsp_display_lock(portMAX_DELAY);
  if (!lv_obj_is_valid(scr)) { bsp_display_unlock(); vTaskDelete(NULL); return; }
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "Pick WiFi");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 6);
  lv_obj_t *l = lv_list_create(scr);
  lv_obj_set_size(l, 310, 168);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 30);
  // dedupe by SSID, keep strongest
  for (int i = 0; i < n; i++) {
    if (!aps[i].ssid[0]) continue;
    bool dup = false;
    for (int j = 0; j < i; j++)
      if (!strcmp(aps[j].ssid, aps[i].ssid)) { dup = true; break; }
    if (dup) continue;
    char lbl[96];
    snprintf(lbl, sizeof(lbl), "%.32s   %ddBm ch%d", aps[i].ssid, aps[i].rssi, aps[i].channel);
    lv_obj_t *b = lv_list_add_btn(l, NULL, lbl);
    // stash a null-terminated copy of the SSID for the click callback
    char *cpy = malloc(33);
    if (cpy) {
      strlcpy(cpy, aps[i].ssid, 33);
      lv_obj_add_event_cb(b, on_pick, LV_EVENT_CLICKED, cpy);
      lv_obj_add_event_cb(b, free_event_data, LV_EVENT_DELETE, cpy);
    }
  }
  if (!n) {
    lv_obj_t *e = lv_label_create(scr);
    lv_label_set_text(e, "No networks found.");
    lv_obj_align(e, LV_ALIGN_CENTER, 0, 0);
  }
  lv_obj_t *row = lv_obj_create(scr);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, 310, 36);
  lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, -2);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *rs = lv_btn_create(row); lv_obj_t *rsl = lv_label_create(rs);
  lv_label_set_text(rsl, "RESCAN");
  lv_obj_add_event_cb(rs, rescan_cb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *bk = lv_btn_create(row); lv_obj_t *bkl = lv_label_create(bk);
  lv_label_set_text(bkl, "BACK");
  lv_obj_add_event_cb(bk, back_to_drawer, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
  vTaskDelete(NULL);
}

void wifi_setup_show_list(void) {
  bsp_display_lock(portMAX_DELAY);
  lv_obj_t *scr = lv_scr_act();
  lv_obj_clean(scr);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, "Scanning WiFi...");
  lv_obj_set_style_text_font(t, &lv_font_montserrat_16, 0);
  lv_obj_align(t, LV_ALIGN_CENTER, 0, 0);
  bsp_display_unlock();
  xTaskCreate(scan_task, "wifiscan", 6144, scr, 5, NULL);
}

// ---------- password screen: compact visible field + huge keyboard ----------
// Own copy of one join request. The SSID and password are copied in the LVGL
// callback, so the worker task never reads widgets that may be deleted.
typedef struct { char ssid[33]; char pass[65]; } join_arg_t;

static void wipe_free_join(join_arg_t *j) {
  if (!j) return;
  memset(j, 0, sizeof(*j)); // clear the password copy before freeing
  free(j);
}

static void join_task(void *a) {
  join_arg_t *j = (join_arg_t *)a;
  bsp_display_lock(portMAX_DELAY);
  if (s_title && lv_obj_is_valid(s_title)) lv_label_set_text(s_title, "Joining...");
  bsp_display_unlock();
  ESP_LOGI(TAG, "join '%s'", j->ssid);
  bool ok = wifi_join(j->ssid, j->pass, 20);
  if (ok) wifi_save(j->ssid, j->pass);
  char m[80]; snprintf(m, sizeof(m), "%.32s %s", j->ssid, ok ? "joined!" : "FAILED - check password");
  notify_push("WiFi", m);
  bsp_display_lock(portMAX_DELAY);
  if (ok) {
    bsp_display_unlock();
    wipe_free_join(j);
    ui_menu_show_home();
    vTaskDelete(NULL);
    return;
  }
  if (s_title && lv_obj_is_valid(s_title)) lv_label_set_text(s_title, "FAILED - retry?");
  bsp_display_unlock();
  wipe_free_join(j);
  vTaskDelete(NULL);
}

static void on_connect(lv_event_t *e) {
  const char *ssid = (const char *)lv_event_get_user_data(e);
  join_arg_t *j = calloc(1, sizeof(*j));
  if (!j) return;
  strlcpy(j->ssid, ssid ? ssid : "", sizeof(j->ssid));
  const char *ta = s_ta ? lv_textarea_get_text(s_ta) : "";
  strlcpy(j->pass, ta ? ta : "", sizeof(j->pass));
  if (xTaskCreate(join_task, "wifijoin", 6144, j, 5, NULL) != pdPASS) {
    wipe_free_join(j);
  }
}

static void show_pass_screen(const char *ssid) {
  bsp_display_lock(portMAX_DELAY);
  lv_obj_t *scr = lv_scr_act();
  lv_obj_clean(scr);
  char title[48]; snprintf(title, sizeof(title), "%.32s", ssid);
  lv_obj_t *t = lv_label_create(scr);
  lv_label_set_text(t, title);
  lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 2);
  s_title = t;
  // compact visible password field (NOT masked so typos are visible)
  s_ta = lv_textarea_create(scr);
  lv_textarea_set_one_line(s_ta, true);
  lv_textarea_set_password_mode(s_ta, false);
  lv_textarea_set_placeholder_text(s_ta, "password (visible)");
  lv_obj_set_size(s_ta, 310, 34);
  lv_obj_align(s_ta, LV_ALIGN_TOP_MID, 0, 24);
  lv_obj_set_style_text_font(s_ta, &lv_font_montserrat_14, 0);
  // big keyboard filling most of the 320x240 display
  lv_obj_t *kb = lv_keyboard_create(scr);
  lv_obj_set_size(kb, 320, 150);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, -32);
  lv_keyboard_set_textarea(kb, s_ta);
  // connect/back row under keyboard
  lv_obj_t *row = lv_obj_create(scr);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, 320, 30);
  lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  char *cpy = malloc(33);
  if (cpy) strlcpy(cpy, ssid ? ssid : "", 33);
  lv_obj_t *go = lv_btn_create(row);
  lv_obj_set_size(go, 150, 28);
  lv_obj_t *gol = lv_label_create(go); lv_label_set_text(gol, "CONNECT"); lv_obj_center(gol);
  if (cpy) {
    lv_obj_add_event_cb(go, on_connect, LV_EVENT_CLICKED, cpy);
    lv_obj_add_event_cb(go, free_event_data, LV_EVENT_DELETE, cpy);
  }
  lv_obj_t *bk = lv_btn_create(row);
  lv_obj_set_size(bk, 150, 28);
  lv_obj_t *bkl = lv_label_create(bk); lv_label_set_text(bkl, "BACK"); lv_obj_center(bkl);
  lv_obj_add_event_cb(bk, back_to_drawer, LV_EVENT_CLICKED, NULL);
  bsp_display_unlock();
}
