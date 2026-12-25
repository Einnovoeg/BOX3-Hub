// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
// Offline-ish voice assistant for BOX-3 (dual mic ES7210 + speaker).
// Stock BOX firmware does "Hi ESP" wake + commands; this port keeps the same
// UX: wake-word task (ESP-SR when flashed, else BOOT-hold push-to-talk),
// commands: time / weather / menu / play / radio / tv / stop / volume.
// No cloud audio leaves the device in default mode.
void voice_init(void);
bool voice_present(void); // mic ok
// Call from UI/BOOT long-press: listen 6s and dispatch. Non-blocking (task).
void voice_listen_async(void);
bool voice_is_listening(void);
void voice_stop(void);
