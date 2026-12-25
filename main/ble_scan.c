// SPDX-License-Identifier: AGPL-3.0-or-later
// Passive BLE discovery built on the ESP-IDF NimBLE host. This follows the
// scanner idea of Evil-M5Project (MIT, 7h30th3r0n3) but only observes
// advertisements: no connections, no advertising, no spoofing.
#include "ble_scan.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_hs_id.h"
#include "host/util/util.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "ble";

static bool s_inited = false;
static volatile bool s_synced = false;
static SemaphoreHandle_t s_mtx = NULL;
static SemaphoreHandle_t s_sync = NULL;
static ble_dev_t s_devs[BLE_SCAN_MAX];
static int s_ndev = 0, s_apple = 0, s_eddy = 0;
// Reason for the last failed start, shown on the Bluetooth screen.
static const char *s_err = "";

const char *ble_scan_last_error(void) { return s_err; }

static void host_task(void *param) {
  (void)param;
  nimble_port_run();
  nimble_port_freertos_deinit();
}

static void on_sync(void) {
  int rc = ble_hs_util_ensure_addr(0);
  if (rc != 0) ESP_LOGW(TAG, "ble_hs_util_ensure_addr rc=%d", rc);
  s_synced = true;
  if (s_sync) xSemaphoreGive(s_sync);
}

// Extract name, company ID and service UUID from raw advertising data.
static void parse_adv(const struct ble_gap_disc_desc *d, char *name, int name_n,
                      uint16_t *company, uint16_t *svc16, bool *apple, bool *eddy) {
  name[0] = 0;
  *company = 0;
  *svc16 = 0;
  *apple = false;
  *eddy = false;
  int off = 0;
  while (off + 1 < d->length_data) {
    uint8_t len = d->data[off];
    if (len == 0 || off + 1 + len > d->length_data) break;
    uint8_t type = d->data[off + 1];
    const uint8_t *p = d->data + off + 2;
    uint8_t plen = len - 1;
    if ((type == 0x08 || type == 0x09) && plen > 0) {
      int n = plen < (name_n - 1) ? plen : (name_n - 1);
      for (int i = 0; i < n; i++) {
        uint8_t c = p[i];
        name[i] = (c >= 0x20 && c <= 0x7E) ? (char)c : '.';
      }
      name[n] = 0;
    } else if (type == 0xFF && plen >= 2) {
      uint16_t cid = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
      if (company == 0 || *company == 0) *company = cid;
      if (cid == 0x004C) *apple = true;
    } else if (type == 0x16 && plen >= 2) {
      uint16_t u = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
      if (*svc16 == 0) *svc16 = u;
      if (u == 0xFEAA) *eddy = true;
    } else if ((type == 0x02 || type == 0x03) && plen >= 2) {
      uint16_t u = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
      if (*svc16 == 0) *svc16 = u;
    }
    off += len + 1;
  }
}

static int gap_event(struct ble_gap_event *event, void *arg) {
  (void)arg;
  if (event->type != BLE_GAP_EVENT_DISC) return 0;
  const struct ble_gap_disc_desc *d = &event->disc;
  char name[20];
  uint16_t company, svc16;
  bool apple, eddy;
  parse_adv(d, name, sizeof(name), &company, &svc16, &apple, &eddy);
  if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
  int idx = -1;
  for (int i = 0; i < s_ndev; i++) {
    if (memcmp(s_devs[i].addr, d->addr.val, 6) == 0) { idx = i; break; }
  }
  if (idx < 0 && s_ndev < BLE_SCAN_MAX) {
    idx = s_ndev++;
    memset(&s_devs[idx], 0, sizeof(s_devs[idx]));
    memcpy(s_devs[idx].addr, d->addr.val, 6);
    s_devs[idx].rssi = -127;
    if (apple) s_apple++;
    if (eddy) s_eddy++;
  }
  if (idx >= 0) {
    if (d->rssi > s_devs[idx].rssi) s_devs[idx].rssi = d->rssi;
    if (name[0] && !s_devs[idx].name[0]) strlcpy(s_devs[idx].name, name, sizeof(s_devs[idx].name));
    if (company && !s_devs[idx].company) s_devs[idx].company = company;
    if (svc16 && !s_devs[idx].service16) s_devs[idx].service16 = svc16;
    if (apple) s_devs[idx].apple = true;
    if (eddy) s_devs[idx].eddystone = true;
  }
  if (s_mtx) xSemaphoreGive(s_mtx);
  return 0;
}

static bool ble_init_once(void) {
  if (s_inited) return true;
  s_mtx = xSemaphoreCreateMutex();
  s_sync = xSemaphoreCreateBinary();
  if (!s_mtx || !s_sync) {
    s_err = "out of memory";
    ESP_LOGE(TAG, "semaphore alloc failed, heap=%u", (unsigned)esp_get_free_heap_size());
    return false;
  }
  // The NimBLE controller and host need internal RAM. Log the free heap on
  // failure so low memory after WiFi start is easy to spot in the serial log.
  esp_err_t err = nimble_port_init();
  if (err != ESP_OK) {
    s_err = "Bluetooth init failed";
    ESP_LOGE(TAG, "nimble_port_init failed: %s, heap=%u min=%u", esp_err_to_name(err),
             (unsigned)esp_get_free_heap_size(), (unsigned)esp_get_minimum_free_heap_size());
    return false;
  }
  ble_hs_cfg.sync_cb = on_sync;
  nimble_port_freertos_init(host_task);
  s_inited = true;
  ESP_LOGI(TAG, "NimBLE host started, heap=%u", (unsigned)esp_get_free_heap_size());
  return true;
}

bool ble_scan_run(int seconds, ble_dev_t *out, int max, int *count,
                  int *apple_n, int *eddystone_n) {
  if (!out || max <= 0) return false;
  if (max > BLE_SCAN_MAX) max = BLE_SCAN_MAX;
  if (seconds < 1) seconds = 1;
  if (seconds > 10) seconds = 10;
  s_err = "";
  if (!ble_init_once()) return false;
  if (!s_synced) {
    // First start shares the radio with WiFi; allow a little more time.
    if (xSemaphoreTake(s_sync, pdMS_TO_TICKS(8000)) != pdTRUE || !s_synced) {
      s_err = "Bluetooth host did not start";
      ESP_LOGW(TAG, "NimBLE did not sync within 8 s, inited=%d heap=%u", (int)s_inited,
               (unsigned)esp_get_free_heap_size());
      return false;
    }
  }

  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_ndev = 0;
  s_apple = 0;
  s_eddy = 0;
  xSemaphoreGive(s_mtx);

  uint8_t own_addr = 0;
  int rc = ble_hs_id_infer_auto(0, &own_addr);
  if (rc != 0) {
    s_err = "Bluetooth address unavailable";
    ESP_LOGW(TAG, "ble_hs_id_infer_auto rc=%d", rc);
    return false;
  }
  struct ble_gap_disc_params p;
  memset(&p, 0, sizeof(p));
  p.filter_duplicates = 1;
  p.passive = 0; // active scan: ask for scan responses so names appear
  ble_gap_disc_cancel();
  rc = ble_gap_disc(own_addr, BLE_HS_FOREVER, &p, gap_event, NULL);
  if (rc != 0) {
    // A short retry covers a scan that is still winding down after a previous
    // run; BLE_HS_EBUSY is the common transient return code.
    ESP_LOGW(TAG, "ble_gap_disc rc=%d, retrying once", rc);
    vTaskDelay(pdMS_TO_TICKS(150));
    rc = ble_gap_disc(own_addr, BLE_HS_FOREVER, &p, gap_event, NULL);
  }
  if (rc != 0) {
    s_err = "Bluetooth scan did not start";
    ESP_LOGW(TAG, "ble_gap_disc rc=%d, heap=%u", rc, (unsigned)esp_get_free_heap_size());
    return false;
  }
  vTaskDelay(pdMS_TO_TICKS(seconds * 1000));
  ble_gap_disc_cancel();
  vTaskDelay(pdMS_TO_TICKS(80)); // let queued reports drain

  int n = 0, ap = 0, ed = 0;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  n = s_ndev < max ? s_ndev : max;
  memcpy(out, s_devs, sizeof(ble_dev_t) * (size_t)n);
  ap = s_apple;
  ed = s_eddy;
  xSemaphoreGive(s_mtx);
  // Sort strongest first.
  for (int i = 0; i < n; i++) {
    for (int j = i + 1; j < n; j++) {
      if (out[j].rssi > out[i].rssi) {
        ble_dev_t t = out[i]; out[i] = out[j]; out[j] = t;
      }
    }
  }
  if (count) *count = n;
  if (apple_n) *apple_n = ap;
  if (eddystone_n) *eddystone_n = ed;
  ESP_LOGI(TAG, "scan: %d devices, %d apple adv, %d eddystone adv", n, ap, ed);
  return true;
}
