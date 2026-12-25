// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
//
// Retro TV player: plays /sdcard/*.mjpeg with an optional matching .pcm
// soundtrack, adds CRT scanlines and light noise, shows a channel OSD, and
// shuffles episodes with a short static burst between them.
//
// File format (same as Martin78b/corem5s3-tv, GPL-3.0, see
// THIRD_PARTY_NOTICES.txt):
//   .mjpeg = repeated [u32 little-endian JPEG length][JPEG bytes]
//   .pcm   = raw 44100 Hz 16-bit mono little-endian (converted with
//            tools/convert_episodes.py)
//
// JPEG frames are decoded with TJpgDec (ChaN, part of LVGL, enabled with
// CONFIG_LV_USE_TJPGD) straight into a 320x240 RGB565 framebuffer in PSRAM,
// which is shown through a full-screen LVGL canvas. Audio goes to the same
// speaker stream helpers as the radio player. Framebuffer and JPEG buffers
// live in PSRAM so the small internal RAM stays free for WiFi/BLE.
#include "tv_player.h"
#include "notify.h"
#include "audio_out.h"
#include "ui_menu.h"
#include "ui_theme.h"
#include "bsp/esp-box-3.h"
#include "lvgl.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "libs/tjpgd/tjpgd.h" // TJpgDec from LVGL (src/ is on the include path)
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

static const char *TAG = "tv";

#define TV_W 320
#define TV_H 240
#define TV_FRAME_MS 66          // ~15 fps
#define TV_JPEG_MAX (160 * 1024) // largest accepted JPEG frame
#define TV_PCM_RATE 44100       // fixed rate of the .pcm files
#define TV_PCM_MONO_BYTES (TV_PCM_RATE * TV_FRAME_MS / 1000 * 2) // per frame

static TaskHandle_t s_task = NULL;
static SemaphoreHandle_t s_mtx = NULL; // serialises play/stop calls
static volatile bool s_stop = false;   // true = stop the task now
static volatile bool s_playing = false;
static char s_eps[64][64];
static int s_n = 0;

// UI objects and the framebuffer. The framebuffer is PSRAM (153 KB); the
// task writes pixels into it and asks LVGL to redraw the canvas.
static lv_obj_t *s_canvas = NULL;
static lv_obj_t *s_osd = NULL;
static uint16_t *s_fb = NULL;

// TJpgDec output target (single TV task, so a file-scope pointer is safe).
static uint16_t *s_dec_fb = NULL;

static void *tv_alloc(size_t n, bool internal) {
  void *p = internal ? heap_caps_malloc(n, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
                     : heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(n);
  return p;
}

static void scan_eps(void) {
  s_n = 0;
  DIR *d = opendir("/sdcard");
  if (!d) return;
  struct dirent *e;
  while ((e = readdir(d)) && s_n < 64) {
    int L = (int)strlen(e->d_name);
    if (L > 6 && !strcasecmp(e->d_name + L - 6, ".mjpeg")) {
      snprintf(s_eps[s_n++], sizeof(s_eps[0]), "%.63s", e->d_name);
    }
  }
  closedir(d);
  // Shuffle once per scan (Fisher-Yates).
  for (int i = s_n - 1; i > 0; i--) {
    int j = esp_random() % (i + 1);
    char t[64];
    memcpy(t, s_eps[i], sizeof(t));
    memcpy(s_eps[i], s_eps[j], sizeof(t));
    memcpy(s_eps[j], t, sizeof(t));
  }
}

void tv_init(void) {
  s_mtx = xSemaphoreCreateMutex();
  scan_eps();
  ESP_LOGI(TAG, "%d episodes", s_n);
}
bool tv_has_episodes(void) {
  // Do not reshuffle the list while the player task is reading it.
  if (!s_task) scan_eps();
  return s_n > 0;
}
int tv_episode_count(void) { return s_n; }
bool tv_is_playing(void) { return s_playing; }

// ---- Screen ---------------------------------------------------------------

static void tv_back_cb(lv_event_t *e);

// Called from the UI with the display lock held. Allocates the framebuffer
// and builds a full-screen canvas with a channel OSD and a BACK button.
bool tv_screen(void *p) {
  lv_obj_t *scr = (lv_obj_t *)p;
  if (!scr) return false;
  ui_screen_prepare(scr);
  if (!s_fb) s_fb = (uint16_t *)tv_alloc(TV_W * TV_H * sizeof(uint16_t), false);
  if (!s_fb) {
    lv_obj_t *l = ui_label(scr, "Out of memory for video", &lv_font_montserrat_12, UI_RED);
    lv_obj_center(l);
    return false;
  }
  memset(s_fb, 0, TV_W * TV_H * sizeof(uint16_t));
  lv_obj_t *c = lv_canvas_create(scr);
  lv_canvas_set_buffer(c, s_fb, TV_W, TV_H, LV_COLOR_FORMAT_RGB565);
  lv_obj_remove_style_all(c);
  lv_obj_set_size(c, TV_W, TV_H);
  lv_obj_set_pos(c, 0, 0);
  lv_obj_set_scrollable(c, false);
  s_canvas = c;

  // Channel label over the video (top-left, readable on bright frames).
  lv_obj_t *o = lv_label_create(c);
  lv_label_set_text(o, "CH --");
  lv_obj_set_style_text_font(o, &lv_font_montserrat_12, 0);
  lv_obj_set_style_text_color(o, UI_COL(UI_TEXT), 0);
  lv_obj_set_style_bg_color(o, UI_COL(UI_BG), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_70, 0);
  lv_obj_set_style_pad_hor(o, 5, 0);
  lv_obj_set_style_pad_ver(o, 2, 0);
  lv_obj_align(o, LV_ALIGN_TOP_LEFT, 4, 4);
  s_osd = o;

  // BACK stops playback and returns to the menu drawer.
  lv_obj_t *b = ui_button(c, &ui_icon_back, "BACK", UI_ACCENT, tv_back_cb, NULL);
  lv_obj_align(b, LV_ALIGN_BOTTOM_RIGHT, -6, -6);
  return true;
}

// Release the canvas pointers and framebuffer. Call after tv_stop() and
// with the display lock held; the canvas object itself is deleted by the
// screen rebuild that follows.
void tv_close_screen(void) {
  s_canvas = NULL;
  s_osd = NULL;
  if (s_fb) { free(s_fb); s_fb = NULL; }
}

// BACK button callback: stop the task first (it may hold the display lock
// only with a timeout, so this cannot deadlock), then rebuild the drawer.
static void tv_back_cb(lv_event_t *e) {
  (void)e;
  tv_stop();
  tv_close_screen();
  ui_menu_show_drawer();
}

// ---- Frame helpers --------------------------------------------------------

static void tv_set_osd(const char *text) {
  if (!bsp_display_lock(100)) return;
  if (s_osd) lv_label_set_text(s_osd, text);
  bsp_display_unlock();
}

// Ask LVGL to show the current framebuffer. Returns false when playback
// stopped or the canvas no longer exists.
static bool tv_push(void) {
  if (s_stop) return false;
  if (!bsp_display_lock(200)) return true; // LVGL busy: skip this frame
  bool ok = s_canvas && !s_stop;
  if (ok) {
    lv_obj_invalidate(s_canvas);
    lv_refr_now(NULL); // flush now so the buffer is not changed mid-flush
  }
  bsp_display_unlock();
  return ok;
}

// Darken every other line (CRT scanlines) and add a little random noise.
static void tv_crt(uint16_t *fb) {
  for (int y = 1; y < TV_H; y += 2) {
    uint16_t *row = fb + y * TV_W;
    for (int x = 0; x < TV_W; x++) {
      uint16_t v = row[x];
      unsigned r = ((v >> 11) & 31) * 3 / 4;
      unsigned g = ((v >> 5) & 63) * 3 / 4;
      unsigned b = (v & 31) * 3 / 4;
      row[x] = (uint16_t)((r << 11) | (g << 5) | b);
    }
  }
  // ~0.5 % of pixels get a small brightness bit flip (snow).
  for (int i = 0; i < TV_W * TV_H / 200; i++) {
    uint32_t idx = esp_random() % (TV_W * TV_H);
    fb[idx] ^= (uint16_t)(esp_random() & 0x1082);
  }
}

static void tv_fill_static(uint16_t *fb) {
  for (int i = 0; i < TV_W * TV_H; i++) {
    uint16_t g = (uint16_t)(esp_random() & 0x3F); // 0..63 gray level
    fb[i] = (uint16_t)((g << 10) | (g << 5) | (g >> 1) | 0x0821);
  }
}

// ---- JPEG decode (TJpgDec) ------------------------------------------------

typedef struct {
  const uint8_t *p;
  size_t len, pos;
} jpg_src_t;

static size_t jpg_in(JDEC *jd, uint8_t *buf, size_t n) {
  jpg_src_t *s = (jpg_src_t *)jd->device;
  size_t left = s->len - s->pos;
  if (n > left) n = left;
  if (buf) memcpy(buf, s->p + s->pos, n);
  s->pos += n;
  return n;
}

// TJpgDec calls this for each decoded MCU block: RGB888 pixels, row-major,
// little-endian rect coordinates. Pixels are mapped to the 320x240 canvas
// with nearest-neighbour scaling so non-320x240 sources still fill it.
static int jpg_out(JDEC *jd, void *bitmap, JRECT *r) {
  const uint8_t *src = (const uint8_t *)bitmap;
  int rw = r->right - r->left + 1;
  for (int y = r->top; y <= r->bottom; y++) {
    int dy = y * TV_H / jd->height;
    if (dy >= TV_H) continue;
    const uint8_t *row = src + (y - r->top) * rw * 3;
    for (int x = r->left; x <= r->right; x++) {
      int dx = x * TV_W / jd->width;
      if (dx >= TV_W) continue;
      // TJpgDec outputs each RGB888 pixel as B, G, R bytes.
      const uint8_t *p = row + (x - r->left) * 3;
      s_dec_fb[dy * TV_W + dx] =
          (uint16_t)(((p[2] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[0] >> 3));
    }
  }
  return 1; // continue decoding
}

// Decode one JPEG frame into fb. Returns 0 on success.
static int tv_decode_jpeg(const uint8_t *data, size_t len, void *pool,
                          size_t pool_sz, uint16_t *fb) {
  if (len < 4 || data[0] != 0xFF || data[1] != 0xD8) return -1;
  s_dec_fb = fb;
  jpg_src_t src = {.p = data, .len = len, .pos = 0};
  JDEC jd;
  JRESULT rc = jd_prepare(&jd, jpg_in, pool, pool_sz, &src);
  if (rc != JDR_OK) { ESP_LOGW(TAG, "jd_prepare %d", (int)rc); return -2; }
  if (jd.width == 0 || jd.height == 0) return -2;
  rc = jd_decomp(&jd, jpg_out, 0);
  if (rc != JDR_OK) { ESP_LOGW(TAG, "jd_decomp %d", (int)rc); return -3; }
  return 0;
}

// ---- Player task ----------------------------------------------------------

static void tv_show_static(const char *label, uint16_t *fb) {
  tv_set_osd(label);
  for (int i = 0; i < 15 && !s_stop; i++) {
    tv_fill_static(fb);
    if (!tv_push()) break;
    vTaskDelay(pdMS_TO_TICKS(100)); // ~1.5 s of snow between episodes
  }
}

static void player_task(void *a) {
  (void)a;
  uint8_t *jpg = (uint8_t *)tv_alloc(TV_JPEG_MAX, false);
  void *work = tv_alloc(4096, true); // TJpgDec work pool (internal RAM)
  int16_t *mono = (int16_t *)tv_alloc(TV_PCM_MONO_BYTES, false);
  int16_t *stereo = (int16_t *)tv_alloc(TV_PCM_MONO_BYTES * 2, false);
  uint16_t *fb = s_fb;
  if (!jpg || !work || !mono || !stereo || !fb) {
    notify_push("TV", "Out of memory");
    goto finish;
  }

  for (int i = 0; i < s_n && !s_stop; i = (i + 1) % s_n) {
    char vpath[96], apath[96];
    snprintf(vpath, sizeof(vpath), "/sdcard/%s", s_eps[i]);
    snprintf(apath, sizeof(apath), "/sdcard/%s", s_eps[i]);
    char *dot = strrchr(apath, '.');
    if (dot) snprintf(dot, sizeof(apath) - (size_t)(dot - apath), ".pcm");

    FILE *vf = fopen(vpath, "rb");
    if (!vf) {
      ESP_LOGW(TAG, "cannot open %s", vpath);
      continue;
    }
    // Audio is optional: missing .pcm, busy audio or no codec = silent video.
    // audio_locked tracks the lock separately from have_audio: a speaker
    // write error mutes the sound but the lock must still be released.
    FILE *af = fopen(apath, "rb");
    bool have_audio = false, audio_locked = false;
    if (af && audio_available() && audio_lock("tv")) {
      audio_locked = true;
      if (audio_open_stream(TV_PCM_RATE)) have_audio = true;
      else { fclose(af); af = NULL; audio_unlock(); audio_locked = false; }
    } else if (af) {
      fclose(af); af = NULL;
    }

    char ch[80];
    snprintf(ch, sizeof(ch), "CH %02d  %.40s", (i % 99) + 1, s_eps[i]);
    notify_push("TV", ch);
    tv_set_osd(ch);
    ESP_LOGI(TAG, "playing %s (audio=%d)", vpath, (int)have_audio);

    int64_t next_us = esp_timer_get_time();
    int frames = 0, bad = 0;
    while (!s_stop) {
      uint8_t hdr[4];
      if (fread(hdr, 1, 4, vf) != 4) break; // end of episode
      uint32_t len = (uint32_t)hdr[0] | ((uint32_t)hdr[1] << 8) |
                     ((uint32_t)hdr[2] << 16) | ((uint32_t)hdr[3] << 24);
      if (len < 2 || len > TV_JPEG_MAX) {
        ESP_LOGW(TAG, "bad frame length %u, stopping episode", (unsigned)len);
        break;
      }
      if (fread(jpg, 1, len, vf) != len) break;
      if (tv_decode_jpeg(jpg, len, work, 4096, fb) == 0) {
        frames++;
        tv_crt(fb);
        if (!tv_push()) break;
      } else {
        bad++; // corrupt frame: skip it, keep audio pace below
      }
      // 66 ms of audio per frame, mono duplicated to stereo for the codec.
      next_us += (int64_t)TV_FRAME_MS * 1000;
      if (have_audio) {
        size_t n = af ? fread(mono, 1, TV_PCM_MONO_BYTES, af) : 0;
        // Short read at the end of the soundtrack: pad the rest with silence.
        if (n < TV_PCM_MONO_BYTES) memset((uint8_t *)mono + n, 0, TV_PCM_MONO_BYTES - n);
        int samples = TV_PCM_MONO_BYTES / 2;
        for (int s = 0; s < samples; s++) {
          stereo[2 * s] = mono[s];
          stereo[2 * s + 1] = mono[s];
        }
        if (audio_write_pcm(stereo, TV_PCM_MONO_BYTES * 2) != 0) {
          ESP_LOGW(TAG, "speaker write failed, muting");
          have_audio = false; // keep the lock until the episode ends
        }
      }
      int64_t wait_us = next_us - esp_timer_get_time();
      if (wait_us > 1000) vTaskDelay(pdMS_TO_TICKS((wait_us + 999) / 1000));
      else next_us = esp_timer_get_time(); // overrun: resync the clock
    }
    fclose(vf);
    if (af) fclose(af);
    if (audio_locked) audio_unlock();
    ESP_LOGI(TAG, "%s done: frames=%d bad=%d", vpath, frames, bad);
    if (s_stop) break;
    char st[24];
    snprintf(st, sizeof(st), "CH --  STATIC");
    tv_show_static(st, fb);
  }

finish:
  free(jpg);
  free(work);
  free(mono);
  free(stereo);
  s_playing = false;
  s_stop = false;
  s_task = NULL;
  vTaskDelete(NULL);
}

void tv_play_async(void) {
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  if (s_task) { xSemaphoreGive(s_mtx); return; }
  scan_eps();
  if (!s_n) {
    xSemaphoreGive(s_mtx);
    notify_push("TV", "No .mjpeg on SD — see tools/convert_episodes.py");
    return;
  }
  if (!s_fb || !s_canvas) {
    xSemaphoreGive(s_mtx);
    notify_push("TV", "Open the TV screen first");
    return;
  }
  s_stop = false;
  s_playing = true;
  if (xTaskCreate(player_task, "tv", 12288, NULL, 5, &s_task) != pdPASS) {
    s_task = NULL;
    s_playing = false;
    notify_push("TV", "Player task failed to start");
  }
  xSemaphoreGive(s_mtx);
}

void tv_stop(void) {
  s_stop = true;
  if (!s_mtx) return;
  xSemaphoreTake(s_mtx, portMAX_DELAY);
  s_stop = true;
  // The task checks s_stop every frame (66 ms) and between audio writes.
  // 3 s is only a safety limit; the task never takes s_mtx.
  for (int i = 0; i < 150 && s_task; i++) vTaskDelay(pdMS_TO_TICKS(20));
  xSemaphoreGive(s_mtx);
}
