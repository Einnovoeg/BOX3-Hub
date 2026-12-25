// SPDX-License-Identifier: AGPL-3.0-or-later
// Shared UI theme and widget helpers for the 320x240 BOX-3 display.
#include "ui_theme.h"
#include "lvgl.h"

void ui_theme_init(void) {
  lv_display_t *disp = lv_display_get_default();
  if (!disp) return;
  // Dark default theme so stock LVGL widgets (keyboard, lists, buttons in
  // older screens) share the same palette as the custom pages.
  lv_display_set_theme(disp, lv_theme_default_init(disp, UI_COL(UI_ACCENT),
                                                   UI_COL(UI_AMBER), true,
                                                   &lv_font_montserrat_12));
}

void ui_screen_prepare(lv_obj_t *scr) {
  if (!scr) return;
  lv_obj_clean(scr);
  lv_obj_set_scrollable(scr, false);
  lv_obj_set_style_bg_color(scr, UI_COL(UI_BG), 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(scr, UI_COL(UI_TEXT), 0);
  lv_obj_set_style_text_font(scr, &lv_font_montserrat_12, 0);
  lv_obj_set_style_pad_all(scr, 0, 0);
  lv_obj_set_style_border_width(scr, 0, 0);
}

lv_obj_t *ui_topbar(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                    const char *right, lv_event_cb_t back_cb, void *back_ud) {
  lv_obj_t *bar = lv_obj_create(scr);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, UI_SCREEN_W, UI_TOPBAR_H);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_bg_color(bar, UI_COL(UI_SURFACE), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_border_side(bar, LV_BORDER_SIDE_BOTTOM, 0);
  lv_obj_set_style_border_width(bar, 1, 0);
  lv_obj_set_style_border_color(bar, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_pad_left(bar, 7, 0);
  lv_obj_set_style_pad_right(bar, 8, 0);
  lv_obj_set_style_pad_column(bar, 6, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(bar, false);

  if (back_cb) {
    lv_obj_t *b = lv_btn_create(bar);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, 26, 24);
    lv_obj_set_style_bg_color(b, UI_COL(UI_SURFACE2), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, UI_COL(UI_ACCENT), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 7, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, UI_COL(UI_BORDER), 0);
    lv_obj_t *bi = ui_icon(b, &ui_icon_back, 15, UI_TEXT);
    lv_obj_center(bi);
    lv_obj_add_event_cb(b, back_cb, LV_EVENT_CLICKED, back_ud);
  } else if (icon) {
    lv_obj_t *im = ui_icon(bar, icon, 18, UI_ACCENT);
    (void)im;
  }

  if (icon && back_cb) {
    // Small page icon after the back button for context.
    ui_icon(bar, icon, 16, UI_MUTED);
  }

  lv_obj_t *t = ui_label(bar, title ? title : "", &lv_font_montserrat_14, UI_TEXT);
  lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
  lv_obj_set_flex_grow(t, 1);

  if (right && right[0]) {
    lv_obj_t *rl = ui_label(bar, right, &lv_font_montserrat_10, UI_ACCENT);
    lv_obj_set_style_text_letter_space(rl, 1, 0);
  }
  return bar;
}

lv_obj_t *ui_page_begin(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                        const char *right, lv_event_cb_t back_cb, void *back_ud) {
  ui_screen_prepare(scr);
  ui_topbar(scr, icon, title, right, back_cb, back_ud);
  lv_obj_t *c = lv_obj_create(scr);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, UI_SCREEN_W, UI_SCREEN_H - UI_TOPBAR_H);
  lv_obj_align(c, LV_ALIGN_TOP_MID, 0, UI_TOPBAR_H);
  lv_obj_set_scrollable(c, false);
  return c;
}

void ui_text_page(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                  const char *body, lv_event_cb_t back_cb, void *back_ud) {
  lv_obj_t *c = ui_page_begin(scr, icon, title, NULL, back_cb, back_ud);
  lv_obj_t *card = ui_card(c);
  lv_obj_set_size(card, UI_SCREEN_W - 12, UI_SCREEN_H - UI_TOPBAR_H - 8);
  lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 2);
  lv_obj_set_style_pad_all(card, 9, 0);
  lv_obj_set_style_pad_row(card, 4, 0);
  lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scrollable(card, true);
  lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_AUTO);

  lv_obj_t *l = ui_label(card, body ? body : "", &lv_font_montserrat_12, UI_TEXT);
  lv_obj_set_width(l, lv_pct(100));
  lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_line_space(l, 3, 0);
}

lv_obj_t *ui_card(lv_obj_t *parent) {
  lv_obj_t *c = lv_obj_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_set_style_bg_color(c, UI_COL(UI_SURFACE), 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(c, 10, 0);
  lv_obj_set_style_border_width(c, 1, 0);
  lv_obj_set_style_border_color(c, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_pad_all(c, 0, 0);
  lv_obj_set_scrollable(c, false);
  return c;
}

lv_obj_t *ui_list(lv_obj_t *parent, int w, int h) {
  lv_obj_t *l = lv_obj_create(parent);
  lv_obj_remove_style_all(l);
  lv_obj_set_size(l, w, h);
  lv_obj_set_flex_flow(l, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(l, 4, 0);
  lv_obj_set_scrollable(l, true);
  lv_obj_set_scroll_dir(l, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_opa(l, LV_OPA_TRANSP, 0);
  return l;
}

lv_obj_t *ui_row(lv_obj_t *list, int h) {
  lv_obj_t *r = lv_obj_create(list);
  lv_obj_remove_style_all(r);
  lv_obj_set_size(r, lv_pct(100), h);
  lv_obj_set_style_bg_color(r, UI_COL(UI_SURFACE), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(r, 8, 0);
  lv_obj_set_style_border_width(r, 1, 0);
  lv_obj_set_style_border_color(r, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_pad_left(r, 8, 0);
  lv_obj_set_style_pad_right(r, 8, 0);
  lv_obj_set_style_pad_column(r, 6, 0);
  lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(r, false);
  return r;
}

lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color) {
  lv_obj_t *l = lv_label_create(parent);
  lv_label_set_text(l, text ? text : "");
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, UI_COL(color), 0);
  return l;
}

lv_obj_t *ui_icon(lv_obj_t *parent, const lv_image_dsc_t *icon, int px, uint32_t color) {
  if (!icon) return NULL;
  if (px < 8) px = 8;
  if (px > 32) px = 32;
  lv_obj_t *im = lv_image_create(parent);
  lv_image_set_src(im, icon);
  lv_obj_set_size(im, px, px);
  lv_image_set_scale(im, (uint32_t)(px * 256 / 32));
  lv_image_set_inner_align(im, LV_IMAGE_ALIGN_CENTER);
  lv_obj_set_style_image_recolor(im, UI_COL(color), 0);
  lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(im, false);
  return im;
}

lv_obj_t *ui_button(lv_obj_t *parent, const lv_image_dsc_t *icon, const char *text,
                    uint32_t accent, lv_event_cb_t cb, void *ud) {
  lv_obj_t *b = lv_btn_create(parent);
  lv_obj_remove_style_all(b);
  lv_obj_set_size(b, LV_SIZE_CONTENT, 28);
  lv_obj_set_style_bg_color(b, UI_COL(UI_SURFACE2), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(b, UI_COL(accent), LV_STATE_PRESSED);
  lv_obj_set_style_radius(b, 9, 0);
  lv_obj_set_style_border_width(b, 1, 0);
  lv_obj_set_style_border_color(b, UI_COL(UI_BORDER), 0);
  lv_obj_set_style_border_color(b, UI_COL(accent), LV_STATE_PRESSED);
  lv_obj_set_style_pad_left(b, 10, 0);
  lv_obj_set_style_pad_right(b, 11, 0);
  lv_obj_set_style_pad_column(b, 5, 0);
  lv_obj_set_style_text_color(b, UI_COL(UI_TEXT), 0);
  lv_obj_set_style_text_color(b, UI_COL(UI_BG), LV_STATE_PRESSED);
  lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scrollable(b, false);
  if (icon) {
    lv_obj_t *im = ui_icon(b, icon, 15, accent);
    lv_obj_set_style_image_recolor(im, UI_COL(UI_BG), LV_STATE_PRESSED);
  }
  if (text && text[0]) {
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
  }
  if (cb) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
  return b;
}

lv_obj_t *ui_signal_bars(lv_obj_t *parent, int rssi, int h) {
  if (h < 8) h = 8;
  lv_obj_t *box = lv_obj_create(parent);
  lv_obj_remove_style_all(box);
  lv_obj_set_size(box, 21, h);
  lv_obj_set_scrollable(box, false);
  int level = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
  uint32_t on = rssi >= -70 ? UI_ACCENT : rssi >= -82 ? UI_AMBER : UI_RED;
  for (int i = 0; i < 4; i++) {
    lv_obj_t *b = lv_obj_create(box);
    lv_obj_remove_style_all(b);
    int bh = 3 + (h - 3) * (i + 1) / 4;
    lv_obj_set_size(b, 3, bh);
    lv_obj_set_pos(b, i * 6, h - bh);
    lv_obj_set_style_radius(b, 1, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, UI_COL(i < level ? on : UI_BORDER), 0);
  }
  return box;
}
