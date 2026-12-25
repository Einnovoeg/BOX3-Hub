// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "app_state.h"
static ui_state_t s = UI_IDLE;
ui_state_t app_state_get(void) { return s; }
void app_state_set(ui_state_t n) { s = n; }
bool app_state_is_idle(void) { return s == UI_IDLE; }
void app_state_radar_tick(bool present, bool person, int secs) {
  if (!present) return; // no SENSOR base: manual BOOT control only
  if (person && (s == UI_IDLE)) s = UI_HOME;
  else if (!person && secs > 120 && s == UI_HOME) s = UI_IDLE;
}
