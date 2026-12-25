# BOX3-Hub

<p align="center">
  <img src="assets/icon.png" width="160" alt="BOX3-Hub icon">
</p>

All-in-one firmware for the **ESP32-S3-BOX-3**: skull idle screen, radar wake,
clock and weather, an icon menu, sensors, internet radio, a web file server,
and passive network and Bluetooth tools. A separate receive-only LTE cell
scanner firmware lives in `apps/nomodem/`.

**License:** AGPL-3.0-or-later. See [LICENSE](LICENSE) and
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-support%20this%20project-ffdd00?logo=buymeacoffee&logoColor=black)](https://buymeacoffee.com/einnovoeg)

If this firmware helps you, you can support the work at
<https://buymeacoffee.com/einnovoeg>. Thank you!

---

## Features

- **IDLE:** fullscreen skull art from `/spiffs/idle_*.jpg`, with a drawn
  fallback pattern when no picture is loaded.
- **Radar wake:** with the SENSOR base, a person wakes the screen to HOME and
  120 s without a person returns to IDLE. Without the SENSOR base, press BOOT
  to wake.
- **HOME:** large clock and date, weather card (Open-Meteo), room temperature
  and humidity (AHT30), radar state, battery level, and notifications.
- **MENU:** 29 icon tiles on three pages (HUB, TOOLS, SYSTEM) with PREV/NEXT.
  - HUB: Clock, Weather, Sensors, Radar, TV, Music, Radio, Voice, Files, Web,
    WiFi, Camera.
  - TOOLS: Scan WiFi, Channels, Open WiFi, Deauth, Probes, Bluetooth, Hosts,
    Ports, Ping, Wardrive, IR, IR Log.
  - SYSTEM: USB, System, Setup, About, Sleep.
- **WiFi:** scan, pick an SSID, type the password on screen, join, and save
  to NVS. The saved network is used at boot.
- **Clock and weather:** SNTP time sync after WiFi connects. When the timezone
  is `auto` (default), the clock uses the network UTC offset. When the
  weather location is empty, the hub asks `ip-api.com` for the city,
  coordinates and UTC offset, saves them to NVS, then fetches the weather.
  Open-Meteo's `utc_offset_seconds` keeps the clock right across daylight
  saving. You can set the location and timezone in **SYSTEM > Setup**.
- **IR remote (SENSOR base):** LEARN captures a NEC remote frame (RMT RX,
  GPIO38), SEND transmits the saved code with a 38 kHz carrier (GPIO39), and
  CLEAR removes it. Every learn/send is written to `/sdcard/ir_log.csv`.
- **TV player:** plays `/sdcard/*.mjpeg` with a matching `.pcm` soundtrack
  (format below). JPEG frames are decoded with TJpgDec (built into LVGL) to
  a 320x240 canvas with CRT scanlines, light snow, a channel label, random
  episode order, and a 1.5 s static burst between episodes. BACK stops it.
- **Music player:** plays `.wav` (16-bit PCM, mono or stereo, 8-48 kHz) and
  `.mp3` from `/sdcard/music` or `/spiffs/music`. Tap a track to play or stop
  it; STOP and NEXT buttons are on the Music screen.
- **Internet radio:** 569 plain-HTTP MP3 stations in 42 countries from
  [Radio Browser](https://www.radio-browser.info/). Pick a country, then a
  station. The hub opens the HTTP stream, skips ICY metadata, decodes MP3
  with [micro-mp3](https://github.com/esphome-libs/micro-mp3) (Apache-2.0),
  and plays it on the ES8311 speaker. Tap the playing station again to stop.
  A stop can also come from another caller (`radio_stop()`), and a stop
  pressed right after a start is honored before playback begins.
- **Web files:** browse and download files from `/sdcard` and `/spiffs` at
  `http://<ip>/` or `http://box3-hub.local/`. Optional HTTP Basic auth can be
  set in menuconfig (`BOX3_WEB_USER` / `BOX3_WEB_PASS`).
- **Network and Bluetooth tools** (passive or own-LAN only): Scan WiFi,
  Channels, Open WiFi, Deauth Watch, Probe Watch, Hosts (ARP sweep), Ports
  (gateway TCP check), Ping (ICMP), Bluetooth (BLE scan), Wardrive CSV log,
  System info.
- **Setup, About, Sleep, Notifications.**

### Bases

| Base | Enables |
|------|---------|
| BOX-3 alone | IDLE art, clock/weather, menu UI, WiFi, web server, net tools |
| DOCK | USB-A host screen (camera/disk/HID) and Pmod |
| SENSOR | Radar wake, AHT30 temperature/humidity, IR learn/send (GPIO38/39), SD card, 18650 battery |
| BRACKET/BREAD | Pmod only |

Reboot after changing the base. Do not hot-swap bases.

---

## Current status

This is **version 1.0.0**, a work in progress.

### Known bugs and limits

- **IR/TV/music (new in this build):** NEC learn/send, TV playback and music
  playback were built and their JPEG decode, MP3 decode and WAV parsing were
  checked on a computer. They were not yet run on a BOX-3 with a SENSOR base
  and an SD card. TV needs `.mjpeg` files converted with the updated
  `tools/convert_episodes.py` (it adds `-pix_fmt yuvj420p`, which TJpgDec
  needs); 4:4:4 JPEGs are rejected. TV audio assumes 44.1 kHz mono `.pcm`.
  IR learn accepts standard NEC frames only (32 bits, no extended protocols
  or repeat-code learning).
- **Radio limits:** MP3 (Layer III) over plain HTTP only, from the built-in
  list. AAC, HLS, HTTPS-only stations, search, and favourites are not
  supported. A stream can be offline or change URL; the screen then shows
  the HTTP or network error. Needs WiFi and the speaker.
- **Bluetooth (BLE):** memory use was reduced and host memory moved to PSRAM
  after scan start failures with WiFi active. If a scan still cannot start,
  the screen shows the real error message. Please report it with the log.
- **Voice assistant:** mic init and a 6 s listen window exist. Wake-word and
  command recognition are not wired.
- **USB host and camera:** the host stack starts from the USB screen, but
  MSD/HID enumeration and UVC preview are not implemented. The USB host also
  disconnects the USB serial console (shared pins).
- **Net tools:** Host Scan only sees hosts that answer ARP in the local /24.
  Port Scan checks 22 common TCP ports on the gateway only. Deauth and Probe
  Watch are 5 s snapshots. BLE scan is receive-only. There are no deauth,
  beacon-spam, evil-twin, karma, portal or handshake-capture modules.
- **LTE scanner:** available only as the separate firmware in
  `apps/nomodem/`, not as a hub tile. No LTE attach, SoftSIM, transmit, or
  live I/Q streaming.
- **RAM headroom:** about 84 KB of internal heap was free at boot on an
  earlier build (measured before the NimBLE memory changes). It was not
  re-measured for this release. Large new in-hub features may need PSRAM or
  removal of other features.
- **Web server:** no upload, delete, or HTTPS. Use it only on a trusted LAN
  and set a web password.
- **Weather/TLS:** weather and location lookups use plain HTTP.
- **Idle art:** `/spiffs/idle_*.jpg` needs the LVGL JPG decoder
  (`CONFIG_LV_USE_TJPGD=y`, now in `sdkconfig.defaults`). If it is off, the
  drawn fallback is shown.
- **DOCK vs BRACKET/BREAD detection:** both look the same in software.
- **16 MB flash / OTA:** no OTA update path. Flash over USB.
- **Hardware verification:** the current build (IR learn/send, TV and music
  playback, and the temporary BLE self-test removed) is flashed on the
  BOX-3, but the chip stays in download mode after USB resets, so its boot
  log was not captured and the on-device tests are still pending. Nothing in
  the IR, TV or music features has run on a BOX-3 yet; only the host checks
  (JPEG decode, WAV parser, MP3 decode, build) pass. Radio playback and radio
  stop/start were checked only on a host computer with a recorded stream,
  not on the speaker. The BLE memory fix is not yet confirmed on a unit
  where the scan failed before. The geo/weather and auto timezone changes
  are built but their on-device logs were not captured. An earlier build of
  this release booted cleanly on a BOX-3 (display, touch and `box3: ready` in
  the boot log). Please test and report results; the next release waits on
  these tests.

### Help wanted

This project is shared so it can be improved. If you can fix an issue above,
please open a pull request or an issue with details (base, logs, steps).
Contributions are welcome: bug fixes, hardware support, media decoders,
voice, USB host, and docs.

---

## Install and build

### Requirements

- ESP32-S3-BOX-3 with a USB-C **data** cable (charge-only cables do not flash).
- **ESP-IDF 5.4.x** (tested with 5.4.1). ESP-IDF 6.x has a conditional
  `espressif/usb` dependency but is not verified. Install ESP-IDF outside the
  project, for example at `/opt/esp-idf`.
- Python 3.10+ (comes with ESP-IDF).
- A FAT32 microSD card (32 GB or smaller) for SD features, optional.
- `ffmpeg` on your PATH, only for the TV converter.

### Dependencies

Fetched from the Espressif Component Registry using `main/idf_component.yml`
and pinned in `dependencies.lock`:

- `espressif/esp-box-3` (display, touch, codec, SD, buttons)
- `esphome/micro-mp3` (MP3 decoder for radio, Apache-2.0)
- `espressif/cjson`, `espressif/mdns`
- `espressif/usb` (ESP-IDF 6.x only; IDF 5.4 uses the built-in `usb`)
- `lvgl/lvgl` and transitively `esp_lvgl_port`, `esp_codec_dev`, `i2c_bus`,
  `button`, `aht30`, `sensor_hub`, `icm42670`, `esp_lcd_touch*`,
  `esp_lcd_ili9341`, `cmake_utilities`

ESP-IDF provides FreeRTOS, WiFi, lwIP, mbedTLS, HTTP server and client, NVS,
SPIFFS/FATFS, RMT, ADC and drivers. `managed_components/` is created at build
time. Do not commit it.

### Build and flash

```bash
. /path/to/esp-idf/export.sh
cd /path/to/BOX3
idf.py set-target esp32s3
idf.py menuconfig   # optional: WiFi, lat/lon, TZ, web auth
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

Notes:

- `sdkconfig` is not committed. It can hold your WiFi credentials.
- Location and timezone can be changed on the device in **SYSTEM > Setup**
  and apply without a rebuild. Defaults are empty label and location and
  `auto` timezone. Enter a POSIX timezone (for example
  `EST5EDT,M3.2.0,M11.1.0`) to turn auto-detect off, or `auto` / empty to
  turn it back on.
- Target is `esp32s3`, 16 MB flash, octal PSRAM at 80 MHz.
- `spiffs/` idle art is built into the `spiffs` partition.
- After flashing, press RESET or power-cycle the board.

### LTE cell scanner (separate firmware)

```bash
. /path/to/esp-idf/export.sh
cd apps/nomodem/apps/cell_scan
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/cu.usbmodem* flash monitor
```

This receive-only console firmware (`lte>` prompt) comes from
[NoModem](https://github.com/jonathanmuller/NoModem) and its ESP-SDR driver
(port of [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr)).

- `scan 1` scans band 1 (1.5 to 3 min). `scan` scans all bands it reaches
  (about 7 min).
- `selftest` checks the decoder with synthetic signals.
- `lock <MHz>` shows a live signal meter. `xtal` shows the crystal correction.

It is not a hub tile: the radio driver needs 192 KB of internal SRAM and CPU
core 1, which the hub cannot spare. Flashing it replaces the hub in the first
4 MB of flash; flash BOX3-Hub again to return. SD card and SPIFFS are kept.
The build fails if any transmit symbol is linked (`no_tx.cmake`).
Details and changes from upstream are in
[apps/nomodem/README.txt](apps/nomodem/README.txt).

### SD card layout (FAT32)

```
/sdcard/music/*.mp3 | *.wav
/sdcard/*.mjpeg + *.pcm      TV format (see below)
/sdcard/ir_log.csv           created on IR events
/sdcard/wardrive.csv         created by the Wardrive tool
```

### TV format and converter

`.mjpeg` = repeated `[u32 little-endian length][JPEG bytes]`. Frames must be
baseline JPEG in 4:2:0 (`yuvj420p`); TJpgDec rejects 4:4:4.
`.pcm` = raw 44100 Hz 16-bit mono little-endian.

```bash
python3 tools/convert_episodes.py -i ~/Videos -o /Volumes/SDCARD --fps 15 --quality 8
```

Convert only videos you own the rights to.

### Project layout

```
CMakeLists.txt / partitions.csv / sdkconfig.defaults
main/             firmware sources and headers, generated radio_stations.h
apps/nomodem/     receive-only LTE cell scanner and ESP-SDR driver
spiffs/           idle art flashed to the spiffs partition
assets/           icon, UI icons (SVG), prepared idle art, source art
tools/            convert_episodes.py, gen_ui_icons.py, gen_radio_stations.py
LICENSE           AGPL-3.0 text
THIRD_PARTY_NOTICES.txt
CHANGELOG.txt
```

---

## Security notes

- The web server uses plain HTTP on your LAN. Set `BOX3_WEB_USER` and
  `BOX3_WEB_PASS` in menuconfig before using it on a shared network. With an
  empty user name the server is open to the LAN, as configured.
- Downloads are limited to `/sdcard/` and `/spiffs/`. Path traversal is
  rejected.
- WiFi credentials are stored in NVS and are not logged. The setup screen
  shows the password while you type it, by design.
- Weather, location lookup and radio streams use plain HTTP. When the weather
  location is empty, the hub sends its public IP to `ip-api.com` for a coarse
  city/offset lookup. Set the location in **SYSTEM > Setup** to avoid this.
  Station data is fixed at build time; the Radio Browser directory is not
  contacted at runtime.
- Use the tools only on your own network and on devices you are authorized
  to test. You are responsible for local radio and network laws.
- `sdkconfig`, `build/`, `managed_components/`, `AGENTS.md`, and session
  notes are kept out of the repository by `.gitignore`.

---

## Licenses and credits

BOX3-Hub is distributed under **AGPL-3.0-or-later**, Copyright (C) 2026
Einnovoeg and contributors.

- [NoModem](https://github.com/jonathanmuller/NoModem) (AGPL-3.0-or-later) and
  [ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr) (GPL-3.0-or-later),
  with srsRAN 4G (AGPL-3.0), onomondo-uicc (GPL-3.0 / BSD-3-Clause) and
  ESP-DSP (Apache-2.0): `apps/nomodem/`.
- [Martin78b/corem5s3-tv](https://github.com/Martin78b/corem5s3-tv) (GPL-3.0):
  TV player concept and file format.
- [7h30th3r0n3/Evil-M5project](https://github.com/7h30th3r0n3/Evil-M5project)
  (MIT): passive diagnostic tool concepts.
- [Radio Browser](https://www.radio-browser.info/): station directory.
- [micro-mp3](https://github.com/esphome-libs/micro-mp3) (Apache-2.0, Kevin
  Ahrendt, forking the PacketVideo OpenCore decoder): radio MP3 decode.
- [Open-Meteo](https://open-meteo.com/): weather data.
- Espressif ESP-IDF, ESP-BSP, LVGL (MIT), cJSON (MIT) and other components
  listed in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

Full credits and license texts are in
[THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) and `apps/nomodem/`.
