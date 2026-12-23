# BOX3-Hub

<p align="center">
  <img src="assets/icon.png" width="160" alt="BOX3-Hub icon">
</p>

Unified ESP32-S3-BOX-3 firmware: skull idle screen, radar wake, clock and
weather, a tile menu, sensors, IR, WiFi tools, a TV player, internet radio,
music, voice, a web file server, and a USB camera/host screen.

**License:** GPL-3.0-or-later (see [LICENSE](LICENSE) and
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-support%20this%20project-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/einnovoeg)

> If this firmware helps you, you can support the work at
> <https://buymeacoffee.com/einnovoeg>. Thank you!

---

## What it does

1. **IDLE** — fullscreen skull art from `/spiffs/idle_*.jpg` (default
   `idle_oni.jpg`, alternate `idle_skulls.jpg`). Caption:
   `RADAR STANDBY | approach to wake | BOOT = menu`.
2. **Radar wake** (SENSOR base, GPIO21) — a person wakes the screen to
   **HOME**. No person for 120 s returns to skull IDLE. Without a SENSOR base,
   press BOOT to wake.
3. **HOME** — clock, date, weather (Open-Meteo, default Seattle 98118),
   room temperature/humidity, radar state, battery, notifications banner.
4. **MENU** (19 tiles) — Clock, Weather, Sensors, Radar, IR, IR Log, USB,
   Camera, Files, Net, WiFi, TV, Voice, Music, Radio, Web, Setup, About, Sleep.
5. **BOOT button** — IDLE → HOME → MENU → HOME. Touch MENU/SLEEP does the same.

### Bases

| Base | Enables |
|------|---------|
| BOX-3 alone | IDLE art, clock/weather, menu UI, WiFi, web server, net tools |
| DOCK | USB-A host screen (camera/disk/HID) and Pmod |
| SENSOR | Radar wake, AHT30 temperature/humidity, IR TX/RX, SD card, 18650 battery ADC |
| BRACKET/BREAD | Pmod only |

Reboot after changing the base. Do not hot-swap bases.

---

## Current status: what works and what does not

This is **version 1.0**. The UI, boot flow, and hardware detection are in
place. Several media and host features are still stubs. Please read this list
before you open an issue.

### Works

- Boot, base detection (AHT30 on main or dock bus, SD probe), display and
  touch startup, backlight.
- IDLE skull art screen and HOME clock/date screen with navigation.
- BOOT button and touch navigation: IDLE ↔ HOME ↔ MENU ↔ app screens.
- Weather fetch from Open-Meteo over WiFi and display on HOME.
- AHT30 room temperature/humidity polling; radar input sampling and
  person/timeout state; 18650 battery voltage and percent on SENSOR base.
- WiFi provisioning tile: scan, pick SSID, on-screen keyboard, join, save to
  NVS; boot uses saved credentials first.
- Web file server at `http://<ip>/` and `http://box3-hub.local/`:
  browse and download files from `/sdcard` and `/spiffs`; optional HTTP Basic
  auth (set `BOX3_WEB_USER` / `BOX3_WEB_PASS` in menuconfig).
- Notifications center and banner.
- SPIFFS mount, SD mount (SENSOR base), audio codec detection, audio lock.
- File listing for TV episodes (`.mjpeg`), music (`.mp3`/`.wav`), and radio
  presets.
- IR code storage in NVS and IR event logging to `/sdcard/ir_log.csv`.
- Legal-only WiFi scan and wardrive log, gateway ping, TCP port check.
- Tools: `tools/convert_episodes.py` converts your own videos to the TV
  player format.

### Does not work yet (needs work)

- **IR learn/send:** RMT channels start, but the NEC decoder/encoder is a stub.
  Learn returns false; send transmits nothing.
- **TV player:** UI starts and cycles a timed preview only. Real MJPEG frame
  decode, PCM audio playback, CRT scanlines, and static are not wired.
- **Music player:** track list and UI exist; audio decode/playback (WAV or
  MP3) is not wired.
- **Radio:** preset list exists; no stream download or MP3 decode playback.
- **Voice assistant:** mic init and 6 s listen window exist; speech recognition
  (ESP-SR wake word + commands) is not wired.
- **USB host and camera:** the host stack starts from the USB screen, but
  MSD/HID enumeration and UVC preview are not implemented. Plugging in the
  USB host also disconnects the USB serial console (shared OTG pins).
- **Net tools extras:** BLE scan is a stub. No port scanner UI.
- **Web server:** upload (`POST /up`) and file delete are not implemented.
  There is no HTTPS; use it only on a trusted LAN and set a web password.
- **Weather/TLS:** weather uses plain HTTP to Open-Meteo. HTTPS is not
  configured.
- **Idle art:** the JPG decoder must be enabled in LVGL config for
  `/spiffs/idle_*.jpg` to show. Otherwise the drawn fallback is used.
- **DOCK vs BRACKET/BREAD detection:** both look the same in software.
- **16 MB flash / OTA:** no OTA update path yet; flash over USB.

### Help wanted

This project is shared so it can be improved. If you can fix an issue above,
send a pull request or open an issue with details (board base, logs, steps).
Contributions are welcome: bug fixes, hardware support, media decoders, voice,
USB host, and documentation.

---

## Install and build

### Requirements

- ESP32-S3-BOX-3 with a USB-C **data** cable (power-only cables will not flash).
- **ESP-IDF 5.4 or newer** (tested with ESP-IDF 5.4 branch and 6.x). Install
  it outside the project, for example at `/opt/esp-idf`.
- Python 3.10+ (comes with ESP-IDF).
- A FAT32 microSD card (32 GB or smaller) for SD features, optional.
- For the TV converter only: `ffmpeg` on your PATH.

### ESP-IDF dependencies

The project fetches these from the Espressif Component Registry using
`main/idf_component.yml` and `dependencies.lock`:

- `espressif/esp-box-3` (BSP, display, touch, codec, SD, buttons)
- `espressif/cjson` (JSON parsing)
- `espressif/mdns` (local hostname)
- `espressif/usb` (USB host stack)
- `lvgl/lvgl` (GUI, pulled in by the BSP)
- `espressif/esp_lvgl_port`, `espressif/esp_codec_dev`, `espressif/i2c_bus`,
  `espressif/button`, `espressif/aht30`, `espressif/sensor_hub`,
  `espressif/icm42670`, `espressif/esp_lcd_touch*`, `espressif/esp_lcd_ili9341`,
  `espressif/cmake_utilities` (pulled in transitively)

Exact versions are pinned in `dependencies.lock`. The `managed_components/`
folder is created automatically at build time; do not commit it.

ESP-IDF itself provides FreeRTOS, WiFi, lwIP, mbedTLS, HTTP server/client,
NVS, SPIFFS/FATFS, RMT, ADC, and drivers.

### Build, flash, monitor

```bash
# 1. Load ESP-IDF (path is an example; use your own ESP-IDF location)
. /path/to/esp-idf/export.sh

# 2. Go to the project
cd /path/to/BOX3

# 3. Configure (optional, first build does this automatically)
idf.py set-target esp32s3
idf.py menuconfig   # BOX3-Hub Configuration: WiFi, lat/lon, TZ, web auth

# 4. Build and flash
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

Notes:

- `sdkconfig` is **not** committed. It contains your WiFi credentials. Keep it
  local.
- The build target is `esp32s3`, flash size 16 MB, PSRAM OCT 80 MHz.
- `spiffs/` (idle art) is built into the `spiffs` partition and flashes with
  the firmware.
- After flashing, press RESET or power-cycle the board.

### SD card layout (FAT32)

```
/sdcard/music/*.mp3 | *.wav
/sdcard/*.mjpeg + *.pcm      (TV format, see below)
/sdcard/ir_log.csv           (created on IR events)
/sdcard/wardrive.csv         (created by Net tile scan)
```

### TV format and converter

`.mjpeg` = repeated `[u32 little-endian length][JPEG bytes]`.
`.pcm` = raw 44100 Hz 16-bit mono little-endian.

```bash
python3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD --fps 15 --quality 8
```

Convert only video you own the rights to.

### Project layout

```
CMakeLists.txt / partitions.csv / sdkconfig.defaults
main/        firmware sources (22 modules + headers)
spiffs/      idle art flashed to the spiffs partition
assets/      icon, prepared idle art (JPG + RGB565), source art
tools/       convert_episodes.py
LICENSE      GPL-3.0 text
THIRD_PARTY_NOTICES.md
CHANGELOG.md
```

---

## Security notes

- The optional web server runs over plain HTTP on your LAN. Set
  `BOX3_WEB_USER` and `BOX3_WEB_PASS` in menuconfig before you enable it on a
  shared network. With an empty user name the server is open to the LAN, as
  configured.
- Downloads are limited to `/sdcard/` and `/spiffs/`. Path traversal is
  rejected.
- WiFi credentials are stored in NVS and are not logged. The setup screen shows
  the password while you type it, by design.
- The firmware is for your own network and devices only. Network tools are
  passive/legal-only. No deauth, evil-twin, karma, or similar features exist.
- `sdkconfig`, `build/`, `managed_components/`, `AGENTS.md`, and session notes
  are excluded from this repository by `.gitignore`.

---

## Known limitations of the license and credits

BOX3-Hub includes a port of the TV player concept from
[Martin78b/corem5s3-tv](https://github.com/Martin78b/corem5s3-tv) (GPL-3.0).
For that reason the whole project is distributed under
**GPL-3.0-or-later**. Full credits and component licenses are in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Buy Me a Coffee

If you like this project: <https://buymeacoffee.com/einnovoeg>

## License

GPL-3.0-or-later. Copyright (C) 2026 Einnovoeg and contributors.
