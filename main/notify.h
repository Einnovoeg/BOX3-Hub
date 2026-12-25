// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Tiny notification center: banner on home screen + bell badge + log screen.
void notify_init(void);
void notify_push(const char *title, const char *body); // thread-safe
int notify_count(void);
int notify_unread(void);
void notify_mark_read(void);
// Copies latest n into provided buffers for UI screen
int notify_latest(char titles[][48], char bodies[][96], int n);
