// SPDX-License-Identifier: AGPL-3.0-or-later
// Passive BLE discovery (NimBLE) for the BLE Scan tool.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define BLE_SCAN_MAX 40

typedef struct {
  uint8_t addr[6];
  int8_t rssi;
  char name[20];        // printable name, empty if none
  uint16_t company;     // manufacturer company ID (0 if none)
  uint16_t service16;   // first 16-bit service UUID (0 if none)
  bool apple;           // manufacturer company ID 0x004C
  bool eddystone;       // service data UUID 0xFEAA
} ble_dev_t;

// Run an active BLE scan for `seconds` and fill up to `max` (<= BLE_SCAN_MAX)
// devices, strongest last-seen RSSI per address. Counts are returned in the
// optional counters. Returns false if NimBLE could not start or scan.
// The scan is receive-only; it never connects or writes to devices.
bool ble_scan_run(int seconds, ble_dev_t *out, int max, int *count,
                  int *apple_n, int *eddystone_n);

// Short human-readable reason for the last failed ble_scan_run() call.
// Returns "" when no failure was recorded.
const char *ble_scan_last_error(void);
