# Changelog

## 1.0.0 — 2026-12-23

First public release of BOX3-Hub.

### Added

- Unified ESP32-S3-BOX-3 firmware with IDLE skull art, HOME clock/weather,
  and a 19-tile MENU drawer.
- Base detection (standalone, DOCK, SENSOR) using AHT30, SD, and radar probes.
- Radar wake/sleep flow: person wakes to HOME, 120 s clear returns to IDLE.
- BOOT button and touch navigation between IDLE, HOME, MENU, and app screens.
- Weather fetch from Open-Meteo with configurable latitude/longitude, units,
  timezone, and refresh interval.
- AHT30 room temperature/humidity polling, radar input sampling, 18650 battery
  ADC reading, SD card mount.
- WiFi provisioning screen: scan, pick SSID, on-screen keyboard, join, NVS save.
- Web file server with directory listing and download for `/sdcard` and
  `/spiffs`, mDNS `box3-hub.local`, and optional HTTP Basic auth.
- Notification center with banner and bell count.
- TV player UI, music player UI, radio preset UI, voice listen window, and
  IR/RMT initialization (media and decode features are still stubs; see
  README).
- IR NVS storage and CSV event log, legal-only WiFi scan/wardrive log,
  gateway ping, TCP port check.
- `tools/convert_episodes.py` for the TV `.mjpeg` + `.pcm` format.
- Project icon, GPL-3.0 license, third-party notices, README, this changelog.

### Security

- Web server downloads restricted to `/sdcard/` and `/spiffs/`; path traversal
  and backslash paths are rejected.
- HTML output escaped and download URLs percent-encoded.
- Optional HTTP Basic auth implemented for the web server (constant-time
  compare) when `BOX3_WEB_USER` is set.
- Safer string handling (`strlcpy`, bounded `snprintf`) for WiFi credentials,
  SSIDs, and episode names.
- `sdkconfig` (may hold credentials), build output, managed components, agent
  notes, and session notes excluded from the repository.

### Known issues

- IR NEC learn/send, TV/video/audio playback, MP3/WAV playback, internet radio
  streaming, ESP-SR voice recognition, USB MSD/HID/UVC, BLE scan, and web
  upload/delete are not implemented yet.
- Weather uses plain HTTP; web server has no HTTPS.
- Idle JPG art requires the LVGL JPG decoder; fallback glyph is used otherwise.
