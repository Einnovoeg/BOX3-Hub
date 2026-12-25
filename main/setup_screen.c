// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "setup_screen.h"
#include "user_settings.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "notify.h"
#include "bsp/esp-box-3.h"
#include "esp_log.h"
#include "lvgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static const char *TAG = "setup";

typedef enum {
  FIELD_LABEL = 0,
  FIELD_LAT,
  FIELD_LON,
  FIELD_TZ,
  FIELD_COUNT
} setup_field_t;

static const char *kNames[FIELD_COUNT] = {"Label", "Latitude", "Longitude", "Timezone"};
static const char *kHints[FIELD_COUNT] = {
    "Optional label, e.g. Home",
    "Latitude, e.g. 47.6062 (empty = auto)",
    "Longitude, e.g. -122.3321 (empty = auto)",
    "auto (network) or POSIX timezone like UTC0",
};
static const size_t kMaxLen[FIELD_COUNT] = {31, 23, 23, 47};

static user_settings_t s_draft;
static setup_field_t s_field = FIELD_LABEL;
static lv_obj_t *s_ta = NULL;
static void field_clicked_cb(lv_event_t *e);

static char *field_ptr(user_settings_t *c, setup_field_t f) {
  switch (f) {
    case FIELD_LABEL: return c->label;
    case FIELD_LAT: return c->lat;
    case FIELD_LON: return c->lon;
    default: return c->tz;
  }
}

static size_t field_cap(setup_field_t f) {
  switch (f) {
    case FIELD_LABEL: return sizeof(s_draft.label);
    case FIELD_LAT: return sizeof(s_draft.lat);
    case FIELD_LON: return sizeof(s_draft.lon);
    default: return sizeof(s_draft.tz);
  }
}

// Trim leading and trailing whitespace and copy into dst.
static void trim_copy(char *dst, size_t n, const char *src) {
  if (!dst || n == 0) return;
  dst[0] = 0;
  if (!src) return;
  while (*src && isspace((unsigned char)*src)) src++;
  size_t len = strlen(src);
  while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
  if (len > n - 1) len = n - 1;
  memcpy(dst, src, len);
  dst[len] = 0;
}

static void setup_back_cb(lv_event_t *e) {
  (void)e;
  ui_menu_show_drawer();
}

static void edit_back_cb(lv_event_t *e) {
  (void)e;
  setup_screen_show(); // discard the edit and return to the field list
}

static void clear_cb(lv_event_t *e) {
  (void)e;
  if (s_ta) lv_textarea_set_text(s_ta, "");
}

static void save_cb(lv_event_t *e) {
  (void)e;
  char val[64];
  trim_copy(val, sizeof(val), s_ta ? lv_textarea_get_text(s_ta) : "");

  // If latitude or longitude is non-empty, require a valid number in range.
  if ((s_field == FIELD_LAT || s_field == FIELD_LON) && val[0]) {
    char *end = NULL;
    double v = strtod(val, &end);
    while (end && isspace((unsigned char)*end)) end++;
    double lo = (s_field == FIELD_LAT) ? -90.0 : -180.0;
    double hi = (s_field == FIELD_LAT) ? 90.0 : 180.0;
    if (!end || end == val || *end || !(v >= lo && v <= hi)) {
      notify_push("Setup", s_field == FIELD_LAT ? "Latitude must be -90 to 90"
                                                : "Longitude must be -180 to 180");
      return;
    }
  }
  if (s_field == FIELD_TZ && !val[0]) strlcpy(val, "auto", sizeof(val));

  strlcpy(field_ptr(&s_draft, s_field), val, field_cap(s_field));
  bool ok = user_settings_save(&s_draft);
  user_settings_apply_timezone();

  user_settings_t now;
  user_settings_copy(&now);
  if (!ok) {
    notify_push("Setup", "Saved in RAM, NVS write failed");
  } else if (!now.lat[0] || !now.lon[0]) {
    notify_push("Setup", "Saved. Weather location auto-detects");
  } else {
    notify_push("Setup", "Saved. Weather updates now");
  }
  setup_screen_show();
}

// Build one tappable field row. Its click opens the on-screen keyboard.
static void add_field_row(lv_obj_t *parent, int y, setup_field_t f,
                          const char *value, const char *placeholder) {
  lv_obj_t *row = lv_btn_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_set_pos(row, 6, y);
  lv_obj_set_size(row, 308, 38);
  lv_obj_set_style_bg_color(row, UI_COL(UI_SURFACE), 0);
  lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(row, UI_COL(UI_SURFACE2), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(row, 1, 0);
  lv_obj_set_style_border_color(row, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_border_color(row, UI_COL(UI_ACCENT), LV_STATE_PRESSED);
  lv_obj_set_style_radius(row, 8, 0);
  lv_obj_set_style_pad_left(row, 10, 0);
  lv_obj_set_style_pad_right(row, 10, 0);
  lv_obj_set_style_pad_column(row, 6, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(row, false);
  lv_obj_add_event_cb(row, field_clicked_cb, LV_EVENT_CLICKED, (void *)(intptr_t)f);

  lv_obj_t *key = ui_label(row, kNames[f], &lv_font_montserrat_12, UI_MUTED);
  lv_obj_set_width(key, 74);
  lv_obj_t *val = ui_label(row, value[0] ? value : placeholder, &lv_font_montserrat_12,
                           value[0] ? UI_TEXT : UI_MUTED);
  lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
  lv_obj_set_flex_grow(val, 1);
}

// Open the editor for one field: textarea, keyboard, and action row.
static void field_clicked_cb(lv_event_t *e) {
  setup_field_t f = (setup_field_t)(intptr_t)lv_event_get_user_data(e);
  if (f < 0 || f >= FIELD_COUNT) return;
  s_field = f;

  bsp_display_lock(portMAX_DELAY);
  lv_obj_t *scr = lv_scr_act();
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_settings, kNames[f], "EDIT", edit_back_cb, NULL);

  // Visible text field. Keyboard text mode can enter letters, digits, '-',
  // '.', ',' and '/' (use the "1#" and symbol keys on the keyboard).
  s_ta = lv_textarea_create(c);
  lv_textarea_set_one_line(s_ta, true);
  lv_textarea_set_password_mode(s_ta, false);
  lv_textarea_set_max_length(s_ta, (uint32_t)kMaxLen[f]);
  lv_textarea_set_placeholder_text(s_ta, kHints[f]);
  lv_obj_set_size(s_ta, 304, 36);
  lv_obj_align(s_ta, LV_ALIGN_TOP_MID, 0, 4);
  lv_obj_set_style_text_font(s_ta, &lv_font_montserrat_14, 0);
  lv_textarea_set_text(s_ta, field_ptr(&s_draft, f));

  lv_obj_t *kb = lv_keyboard_create(c);
  lv_obj_set_size(kb, 320, 136);
  lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, -32);
  lv_keyboard_set_textarea(kb, s_ta);

  // Bottom action row: CLEAR, SAVE, CANCEL.
  lv_obj_t *row = lv_obj_create(c);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, 320, 32);
  lv_obj_align(row, LV_ALIGN_BOTTOM_MID, 0, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lv_obj_t *clear = lv_btn_create(row);
  lv_obj_set_size(clear, 96, 28);
  lv_obj_t *cl = lv_label_create(clear);
  lv_label_set_text(cl, "CLEAR");
  lv_obj_center(cl);
  lv_obj_add_event_cb(clear, clear_cb, LV_EVENT_CLICKED, NULL);

  lv_obj_t *save = lv_btn_create(row);
  lv_obj_set_size(save, 96, 28);
  lv_obj_set_style_bg_color(save, UI_COL(UI_ACCENT), 0);
  lv_obj_t *sl = lv_label_create(save);
  lv_label_set_text(sl, "SAVE");
  lv_obj_set_style_text_color(sl, UI_COL(UI_BG), 0);
  lv_obj_center(sl);
  lv_obj_add_event_cb(save, save_cb, LV_EVENT_CLICKED, NULL);

  lv_obj_t *cancel = lv_btn_create(row);
  lv_obj_set_size(cancel, 96, 28);
  lv_obj_t *xl = lv_label_create(cancel);
  lv_label_set_text(xl, "CANCEL");
  lv_obj_center(xl);
  lv_obj_add_event_cb(cancel, edit_back_cb, LV_EVENT_CLICKED, NULL);

  bsp_display_unlock();
}

void setup_screen_show(void) {
  user_settings_copy(&s_draft);
  bsp_display_lock(portMAX_DELAY);
  lv_obj_t *scr = lv_scr_act();
  lv_obj_t *c = ui_page_begin(scr, &ui_icon_settings, "Setup", "NVS", setup_back_cb, NULL);

  int y = 4;
  add_field_row(c, y, FIELD_LABEL, s_draft.label, "(auto from network)"); y += 42;
  add_field_row(c, y, FIELD_LAT, s_draft.lat, "(auto-detect)"); y += 42;
  add_field_row(c, y, FIELD_LON, s_draft.lon, "(auto-detect)"); y += 42;
  add_field_row(c, y, FIELD_TZ, s_draft.tz, "auto");

  bool configured = s_draft.lat[0] && s_draft.lon[0];
  char note[200];
  snprintf(note, sizeof(note),
           "Weather: %s\nLocation and time zone auto-detect from the network when empty.\nTap a field to edit. Saved to NVS.",
           configured ? "on" : "auto-detect");
  lv_obj_t *n = ui_label(c, note, &lv_font_montserrat_10, UI_MUTED);
  lv_obj_set_width(n, 304);
  lv_label_set_long_mode(n, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 174);

  bsp_display_unlock();
  ESP_LOGI(TAG, "setup shown (weather %s)", configured ? "on" : "off");
}
