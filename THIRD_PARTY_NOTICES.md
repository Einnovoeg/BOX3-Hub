# Third-Party Notices

BOX3-Hub is licensed under the **GNU General Public License v3.0 or later**
(`GPL-3.0-or-later`). See [LICENSE](LICENSE). This file lists third-party
software and art used by the project and the credit required by each license.

## Upstream projects

| Project | Author | License | Use in BOX3-Hub |
|---------|--------|---------|-----------------|
| [Martin78b/corem5s3-tv](https://github.com/Martin78b/corem5s3-tv) | Martin78b | GPL-3.0 | TV player concept, `.mjpeg` + `.pcm` file format, CRT/shuffle/OSD idea, and `tools/convert_episodes.py` workflow. Ported to the ESP32-S3-BOX-3 in `main/tv_player.c` and `main/tv_player.h`. See "Modifications" below. |
| [ESP-IDF](https://github.com/espressif/esp-idf) | Espressif Systems | Apache-2.0 | Build system, drivers, WiFi, HTTP server/client, FreeRTOS, mbedTLS. |
| [esp-box-3 BSP](https://components.espressif.com/components/espressif/esp-box-3) | Espressif Systems | Apache-2.0 | Board support package (display, touch, codec, SD, buttons). |
| [LVGL](https://github.com/lvgl/lvgl) | LVGL Kft. and contributors | MIT | Embedded GUI toolkit. |
| [cJSON](https://github.com/DaveGamble/cJSON) | Dave Gamble and contributors | MIT | JSON parsing for weather and tooling. |

### Modifications to Martin78b/corem5s3-tv

`main/tv_player.c` is an independent C port for LVGL + ESP-IDF, not a copy of
upstream source. It preserves the upstream file format and playback concept.
The full source of this port is published in this repository under GPL-3.0,
satisfying the license of the original work. Any redistribution of binaries
must include this source and this notice.

## ESP Component Registry dependencies

These components are declared in `main/idf_component.yml` and pinned in
`dependencies.lock`. They are downloaded at build time and are **not** stored
in this repository. All are Apache-2.0 except LVGL (MIT) and cJSON (MIT).

| Component | Version | License | Author |
|-----------|---------|---------|--------|
| espressif/aht30 | 1.0.0~1 | Apache-2.0 | Espressif Systems |
| espressif/button | 4.2.3 | Apache-2.0 | Espressif Systems |
| espressif/cjson | 1.7.19~2 | MIT | Espressif Systems (cJSON by Dave Gamble) |
| espressif/cmake_utilities | 0.5.3 | Apache-2.0 | Espressif Systems |
| espressif/esp-box-3 | 3.2.1 | Apache-2.0 | Espressif Systems |
| espressif/esp_codec_dev | 1.5.11 | Apache-2.0 | Espressif Systems |
| espressif/esp_lcd_ili9341 | 2.1.0 | Apache-2.0 | Espressif Systems |
| espressif/esp_lcd_touch | 1.2.1 | Apache-2.0 | Espressif Systems |
| espressif/esp_lcd_touch_gt911 | 1.2.2 | Apache-2.0 | Espressif Systems |
| espressif/esp_lcd_touch_tt21100 | 1.2.1 | Apache-2.0 | Espressif Systems |
| espressif/esp_lvgl_port | 2.9.3 | Apache-2.0 | Espressif Systems |
| espressif/i2c_bus | 1.5.2 | Apache-2.0 | Espressif Systems |
| espressif/icm42670 | 2.1.0~1 | Apache-2.0 | Espressif Systems |
| espressif/mdns | 1.16.1 | Apache-2.0 | Espressif Systems |
| espressif/sensor_hub | 0.1.5 | Apache-2.0 | Espressif Systems |
| espressif/usb | 1.4.1 | Apache-2.0 | Espressif Systems |
| lvgl/lvgl | 9.6.1 | MIT | LVGL Kft. |

Exact resolved versions are recorded in `dependencies.lock`. Each component
ships its own license file in its component directory; the Apache-2.0 and MIT
texts are also included in the standard distribution of those projects.

## Art and media

- `spiffs/idle_oni.jpg`, `assets/idle_oni_320x240.*` — skull/oni idle art
  supplied by the project owner.
- `spiffs/idle_skulls.jpg`, `assets/idle_skulls_320x240.*` — skull idle art
  supplied by the project owner.
- `assets/icon.png` — BOX3-Hub project icon made for this repository.
- `assets/source/oni_chaos.png`, `assets/source/SkullPaper.png` — original source
  art supplied by the project owner.

If you believe an asset is missing a credit, please open an issue and it will
be fixed.

## External services and streams (runtime, not bundled)

- Weather: [Open-Meteo](https://open-meteo.com/) free API (CC BY 4.0 data).
- Radio presets: KEXP, KNKX and SomaFM public internet streams. Streams are
  not redistributed by this project and are for personal listening only.
- Time: NTP (`pool.ntp.org`, `time.google.com`).
