// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// NEC IR learn/send via RMT. BOX-3 SENSOR: TX=GPIO39, RX=GPIO38, 38 kHz carrier.
void ir_init(bool has_sensor);
bool ir_has_sensor(void);
// Blocking learn with timeout: waits for one NEC frame and returns the raw
// 16-bit address and command words (complement bytes kept as received).
// Returns false on timeout, wrong protocol or no sensor.
bool ir_learn(uint16_t *out_addr, uint16_t *out_cmd, int timeout_ms);
// Transmit a NEC frame with the given address and command words.
bool ir_send(uint16_t addr, uint16_t cmd);
// NVS persistence
bool ir_load(uint16_t *addr, uint16_t *cmd);
void ir_save(uint16_t addr, uint16_t cmd);
void ir_clear(void);
// IR signal logger: appends every learn/send + raw pulse dump to /sdcard/ir_log.csv
// (falls back to /spiffs/ir_log.csv). Timestamped, viewable in Files + web server.
void ir_log_event(const char *kind, uint16_t addr, uint16_t cmd, const char *raw);
int ir_log_read(char *buf, int n); // latest log tail for UI
