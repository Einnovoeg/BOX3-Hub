// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#include "notify.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <string.h>

#define N_MAX 20
static char s_t[N_MAX][48], s_b[N_MAX][96];
static int s_head = 0, s_cnt = 0, s_unread = 0;
static SemaphoreHandle_t s_m;

void notify_init(void) { s_m = xSemaphoreCreateMutex(); }
void notify_push(const char *t, const char *b) {
  if (!s_m) return;
  xSemaphoreTake(s_m, portMAX_DELAY);
  strncpy(s_t[s_head], t ? t : "", 47); s_t[s_head][47] = 0;
  strncpy(s_b[s_head], b ? b : "", 95); s_b[s_head][95] = 0;
  s_head = (s_head + 1) % N_MAX;
  if (s_cnt < N_MAX) s_cnt++;
  s_unread++;
  xSemaphoreGive(s_m);
}
int notify_count(void) { return s_cnt; }
int notify_unread(void) { return s_unread; }
void notify_mark_read(void) { s_unread = 0; }
int notify_latest(char tt[][48], char bb[][96], int n) {
  if (!s_m) return 0;
  xSemaphoreTake(s_m, portMAX_DELAY);
  int k = s_cnt < n ? s_cnt : n;
  for (int i = 0; i < k; i++) {
    int idx = (s_head - 1 - i + N_MAX * 2) % N_MAX;
    strcpy(tt[i], s_t[idx]); strcpy(bb[i], s_b[idx]);
  }
  xSemaphoreGive(s_m);
  return k;
}
