// SPDX-License-Identifier: AGPL-3.0-or-later
// Shared UI theme and widget helpers for the 320x240 BOX-3 display.
#pragma once
#include "lvgl.h"
#include "ui_icons.h"

// Palette: dark CRT panel with cyan and amber signal colours.
#define UI_BG       0x070B10
#define UI_SURFACE  0x111923
#define UI_SURFACE2 0x1B2836
#define UI_BORDER   0x2B3C4C
#define UI_TEXT     0xF1F6FB
#define UI_MUTED    0x8B9BAA
#define UI_ACCENT   0x35E0E6
#define UI_AMBER    0xFFB020
#define UI_RED      0xFF4D5E
#define UI_GREEN    0x49E08A

#define UI_COL(x) lv_color_hex(x)
#define UI_SCREEN_W 320
#define UI_SCREEN_H 240
#define UI_TOPBAR_H 30

// Apply the dark LVGL default theme to the active display. Call once after
// bsp_display_start().
void ui_theme_init(void);

// Clear a screen, set the dark background and remove scrolling.
void ui_screen_prepare(lv_obj_t *scr);

// Add a 320x30 top bar. If back_cb is non-NULL a round back button is shown
// on the left; the callback gets back_ud. "right" is optional small text on
// the right (e.g. a page label). Returns the bar object.
lv_obj_t *ui_topbar(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                    const char *right, lv_event_cb_t back_cb, void *back_ud);

// Prepare a screen with top bar and return a transparent 320x210 content
// container aligned below the bar.
lv_obj_t *ui_page_begin(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                        const char *right, lv_event_cb_t back_cb, void *back_ud);

// Full text page: top bar plus a scrollable card with wrapped body text.
void ui_text_page(lv_obj_t *scr, const lv_image_dsc_t *icon, const char *title,
                  const char *body, lv_event_cb_t back_cb, void *back_ud);

// Styled surface card (caller sets size/position).
lv_obj_t *ui_card(lv_obj_t *parent);

// Scrollable vertical list container.
lv_obj_t *ui_list(lv_obj_t *parent, int w, int h);

// A row card inside a list (width follows the list, fixed height).
lv_obj_t *ui_row(lv_obj_t *list, int h);

// Label with font and colour.
lv_obj_t *ui_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color);

// Icon image scaled to px x px and tinted with color.
lv_obj_t *ui_icon(lv_obj_t *parent, const lv_image_dsc_t *icon, int px, uint32_t color);

// Pill button with optional icon and label. Returns the button (content sized).
lv_obj_t *ui_button(lv_obj_t *parent, const lv_image_dsc_t *icon, const char *text,
                    uint32_t accent, lv_event_cb_t cb, void *ud);

// Small 4-bar signal strength graphic for rssi (dBm). Returns 22 x h object.
lv_obj_t *ui_signal_bars(lv_obj_t *parent, int rssi, int h);
