# NoModem + ESP-SDR radio firmware (receive-only LTE cell scanner)

This folder is a vendored, receive-only subset of
[NoModem](https://github.com/jonathanmuller/NoModem) by jonathanmuller,
licensed under **AGPL-3.0-or-later**, at upstream commit
`5fafc6b566c5b2a5457227e894360e659196ed0e`.

The ESP32-S3 radio driver in `components/esp_sdr` is a port of
[ESPARGOS/esp-sdr](https://github.com/ESPARGOS/esp-sdr)
(GPL-3.0-or-later, upstream commit
`1fe55351036337359bcac1ccca6db04c32fde4f8`), via
[esp-sdr-zephyr](https://github.com/cyber-murmel/esp-sdr-zephyr). It is
rewritten and extended by NoModem. Full licenses and copyrights are in
`LICENSE`, `third_party/*/LICENSE*` and each source file's SPDX header.

## What it does

`apps/cell_scan` turns the ESP32-S3 Wi-Fi radio into a receive-only SDR. Raw
I/Q samples from the radio are used to find LTE cells (PSS/SSS), read MIB/SIB1
and measure the board crystal. It is a console firmware (prompt `lte>`) with
these commands:

| Command | Meaning |
|---|---|
| `scan 1` | Scan LTE band 1 (about 1.5 to 3 minutes) |
| `scan` | Scan every FDD band the radio reaches (about 7 minutes) |
| `selftest` | Check the search with built-in synthetic signals (no antenna needed) |
| `lock <MHz>` | Live signal meter for one frequency |
| `xtal` | Show the stored crystal correction |

**No transmit code is linked.** The post-build check `no_tx.cmake` fails the
build if any `esp_sdr_dac_*` or `esp_sdr_tx_*` symbol is in the image. There is
no SoftSIM, no LTE attach, and no network connection in this build.

## Why this is a separate firmware

This scanner is **not** linked into BOX3-Hub. That would not fit:

- The radio driver reserves 192 KB of internal SRAM
  (`0x3FCB0000..0x3FCE0000`) for its capture banks.
- BOX3-Hub's own static data ends at `0x3FCC6F70`, inside that range, and its
  boot-time internal heap has only about 84 KB free.
- The radio capture task owns CPU core 1 and the radio while it scans. Wi-Fi
  and BLE cannot run at the same time.

So this folder is built and flashed as its own firmware. Flashing it replaces
the hub partition table and app in the first 4 MB of flash. Flash BOX3-Hub
again to return to the hub. SD card and SPIFFS data are not touched.

## Build and flash

The upstream project asks for ESP-IDF 6.1.1. This copy builds with the
project's ESP-IDF 5.4.1 because of the small compatibility changes listed
below.

```bash
# 1. Load ESP-IDF 5.4.1 (same environment as BOX3-Hub)
. /path/to/esp-idf/export.sh

# 2. Build from this folder
cd apps/nomodem/apps/cell_scan
idf.py set-target esp32s3
idf.py build

# 3. Flash ONLY the verified BOX-3 port, then open the console
idf.py -p /dev/cu.usbmodem* flash monitor
```

The image uses `nvs` at `0x9000`, `phy_init` at `0xf000` and a factory app of
`0x3F0000` bytes at `0x10000`. The console is the S3 native USB Serial/JTAG
(115200 baud default). The serial port is the same one BOX3-Hub uses.

## Hardware, safety and privacy

- Requires an ESP32-S3 (the BOX-3 has one) and an antenna. The BOX-3 main
  unit has a built-in 2.4 GHz PCB antenna only; it has no external antenna
  connector. A wide-band antenna hears more cells.
- **Receive-only.** Listening to LTE broadcast signals is allowed in most
  countries, but check your local rules. Transmitting on LTE frequencies
  without permission is illegal; no transmit path is included here.
- A scan result (cell ID + tracking area + operator) can show where you are.
  Hide those fields before you post a scan.
- The first scan writes a crystal correction value to NVS. This value is
  specific to the board.

## Tested on BOX-3 (2026-12-23)

The rebuilt scanner image `0x68320` (426,784 bytes, shared `scan_alloc.h`
helper and band-range lookup) was flashed to an ESP32-S3-BOX-3 (16 MB flash,
16 MB octal PSRAM) and run from the `lte>` console:

- `selftest` **passed**: 30 synthetic cells, 0 wrong; noise only: 0 phantoms
  of 10; per burst: search 52 ms, identify 504 ms.
- `scan 23` **completed with 0 cells**: 2180.0–2200.0 MHz, 201 points
  (0 not tunable), 69 s, no errors.
- `scan 4` **completed with 0 cells**: 2110.0–2155.0 MHz, 451 points
  (0 not tunable), 155 s, no errors.
- Heap after `scan 4`: 74,440 bytes internal free (largest block 31,744),
  16,709,116 bytes PSRAM free.

Earlier image `0x682d0` (426,704 bytes) covered the other reachable FDD bands:

- `scan 1` **completed with 0 cells**: 601 points (0 not tunable), 207 s, no
  errors.
- **All other reachable FDD bands also found 0 cells**: band 2 (601 points,
  207 s), band 3 at 1840–1880 MHz (401 points, 138 s), band 7 (701 points,
  242 s), band 30 (101 points, 35 s), band 70 (250 points, 86 s),
  1970–1995 MHz (251 points, 87 s) and 2170–2200 MHz (301 points, 104 s).
- `diag 2140` showed normal capture: power -42.7 dBFS (1 MHz part -54.5),
  floor 0.076, and no PSS peak.
- After those scans the internal heap was healthy: 74,772 bytes free,
  16,709,116 bytes PSRAM free.

The selftest shows that the search and decoder work. No real LTE signal was
heard at the test location. The cause is likely the antenna (the built-in
2.4 GHz PCB antenna is away from the LTE bands) or missing in-band coverage;
it is not a firmware failure.

## Changes from upstream NoModem (2026-12-23)

Small patches to build with ESP-IDF 5.4.1 on a project path that contains a
space:

1. `components/sdr_os/CMakeLists.txt`: IDF 6 component names `esp_hal_usb`
   and `esp_hal_uart` changed to IDF 5.4 `hal` and `esp_hw_support`.
2. `components/sdr_os/include/sdr_builtins.h`: fallback definitions for
   `CMPLXF` (uses `__builtin_complex`) and `EKEYREJECTED` (129), which IDF
   5.4 newlib does not provide.
3. `components/lte_netif/lte_netif.c`: `lte_netif_input` returns `void`
   (the IDF 5.x lwIP input callback signature) instead of `esp_netif_recv_ret_t`.
   This component is not used by the scanner link, but it is in the component
   set that cell_scan configures.
4. `components/lte_phy`, `components/lte_ue`, `components/phy10` CMakeLists:
   force-include `sdr_builtins.h` with two compile options instead of a
   `SHELL:` grouped option, so paths with spaces work.
5. `apps/cell_scan/main/scan_alloc.h` (new), used by `scan.c` and `pss.c`:
   one shared `scan_buf_alloc()` helper gives 16-byte aligned buffers from
   PSRAM when the board has it (`MALLOC_CAP_SPIRAM`), with internal RAM as
   fallback. An `ESP_PLATFORM` guard keeps the PC build of `pss.c` on the
   standard `aligned_alloc()`. On the BOX-3 the internal heap is small (about
   142 KB) and fragmented; the PSRAM-first allocation fixes the `scan` start
   failure with error `-12` (ENOMEM). `scan_init()` frees the burst and PSS
   buffers if a later start step fails. This keeps a healthy internal heap
   during and after a scan.

Removed from the upstream checkout: the `lte_sockets` and `mhz20` apps, docs
and images, the example `private/` lab folder, scripts and host tests. The
`lte_ue`, `phy10`, `lte_netif` and `third_party/onomondo-uicc` files are kept
because the configured component set and Kconfig use them; the `no_tx` check
still confirms the linked scanner image has no transmit entry points.

## Credits

- NoModem by jonathanmuller, AGPL-3.0-or-later:
  <https://github.com/jonathanmuller/NoModem>
- ESP-SDR by the ESPARGOS project (Florian Euchner, Zoltan Doczi, 14sea and
  contributors), GPL-3.0-or-later: <https://github.com/ESPARGOS/esp-sdr>
- srsRAN 4G by Software Radio Systems Limited, AGPL-3.0:
  <https://github.com/srsran/srsRAN_4G>
- onomondo-uicc by Onomondo, GPL-3.0 (Milenage/AES files also BSD-3-Clause):
  <https://github.com/onomondo/onomondo-uicc>
- ESP-DSP by Espressif Systems, Apache-2.0:
  <https://github.com/espressif/esp-dsp>
- esp-sdr-zephyr port by cyber-murmel:
  <https://github.com/cyber-murmel/esp-sdr-zephyr>
