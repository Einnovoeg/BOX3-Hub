// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub web file server.
// Serves a simple browse/download page for the SD card (/sdcard) and SPIFFS
// (/spiffs). Optional HTTP Basic auth is enabled when CONFIG_BOX3_WEB_USER is
// non-empty. Downloads are restricted to the two mount points and path
// traversal ("..", backslash) is rejected. The server is read-only: there is
// no upload or delete endpoint.
#include "web_file_server.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_log.h"
#include "mdns.h"
#include "mbedtls/base64.h"
#include "lwip/inet.h"
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char *TAG = "webfs";
static httpd_handle_t s_srv = NULL;
static char s_url[64] = "";

#ifndef CONFIG_BOX3_WEB_USER
#define CONFIG_BOX3_WEB_USER ""
#endif
#ifndef CONFIG_BOX3_WEB_PASS
#define CONFIG_BOX3_WEB_PASS ""
#endif

// Send the same 401 challenge on every auth failure path. Returning false from
// this helper lets callers write "if (!auth_fail(r)) return ESP_OK;".
static bool auth_fail(httpd_req_t *r) {
  httpd_resp_set_status(r, "401 Unauthorized");
  httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"BOX3-Hub\"");
  httpd_resp_send(r, "Authentication required", HTTPD_RESP_USE_STRLEN);
  return false;
}

// Returns true when the request may proceed. If auth is configured and the
// request has no valid Basic credentials, a 401 challenge is sent and false
// is returned.
static bool auth_check(httpd_req_t *r) {
  if (CONFIG_BOX3_WEB_USER[0] == '\0') return true; // open LAN mode (explicit config)
  char hdr[256];
  if (httpd_req_get_hdr_value_str(r, "Authorization", hdr, sizeof(hdr)) != ESP_OK ||
      strncmp(hdr, "Basic ", 6) != 0) {
    return auth_fail(r);
  }
  char creds[160];
  int n = snprintf(creds, sizeof(creds), "%s:%s", CONFIG_BOX3_WEB_USER, CONFIG_BOX3_WEB_PASS);
  if (n <= 0 || n >= (int)sizeof(creds)) return auth_fail(r);
  unsigned char expected[256];
  size_t elen = 0;
  if (mbedtls_base64_encode(expected, sizeof(expected), &elen,
                            (const unsigned char *)creds, (size_t)n) != 0) {
    return auth_fail(r);
  }
  const char *got = hdr + 6;
  // Constant-time compare of the encoded credential. The length check comes
  // first and only reveals the fixed length of the configured credential.
  if (strlen(got) != elen) return auth_fail(r);
  unsigned char diff = 0;
  for (size_t i = 0; i < elen; i++) diff |= (unsigned char)got[i] ^ expected[i];
  return diff == 0 ? true : auth_fail(r);
}

// Only regular files below the two mounted roots may be downloaded.
static bool path_allowed(const char *p) {
  if (!p || !p[0] || strlen(p) > 180) return false;
  if (strstr(p, "..") || strchr(p, '\\')) return false;
  if (strncmp(p, "/sdcard/", 8) != 0 && strncmp(p, "/spiffs/", 8) != 0) return false;
  return true;
}

// Escape text for safe HTML output. Always NUL-terminates when outn > 0.
static void html_escape(const char *in, char *out, int outn) {
  if (!out || outn <= 0) return;
  int o = 0;
  for (int i = 0; in && in[i] && o < outn - 7; i++) {
    const char *rep = NULL;
    char c = in[i];
    if (c == '&') rep = "&amp;";
    else if (c == '<') rep = "&lt;";
    else if (c == '>') rep = "&gt;";
    else if (c == '"') rep = "&quot;";
    else if (c == '\'') rep = "&#39;";
    if (rep) { strcpy(out + o, rep); o += (int)strlen(rep); }
    else out[o++] = c;
  }
  out[o] = 0;
}

// Percent-encode a query value for hrefs. "/" stays literal; everything else
// outside the unreserved set becomes %XX.
static void url_encode(const char *in, char *out, int outn) {
  static const char hex[] = "0123456789ABCDEF";
  if (!out || outn <= 0) return;
  int o = 0;
  for (int i = 0; in && in[i] && o < outn - 3; i++) {
    unsigned char c = (unsigned char)in[i];
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~' || c == '/') {
      out[o++] = (char)c;
    } else {
      out[o++] = '%';
      out[o++] = hex[c >> 4];
      out[o++] = hex[c & 0x0F];
    }
  }
  out[o] = 0;
}

// Decode %XX escapes in a query value. Reject malformed escapes and NUL bytes
// so the decoded string is a clean path for the allowlist check.
static int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static bool url_decode(const char *in, char *out, int outn) {
  if (!in || !out || outn <= 0) return false;
  int o = 0;
  for (int i = 0; in[i]; i++) {
    int v;
    if (in[i] == '%') {
      int hi = in[i + 1] ? hex_val(in[i + 1]) : -1;
      int lo = (hi >= 0 && in[i + 2]) ? hex_val(in[i + 2]) : -1;
      if (hi < 0 || lo < 0) return false;
      v = (hi << 4) | lo;
      i += 2;
      if (v == 0) return false; // encoded NUL would truncate the path
    } else {
      v = (unsigned char)in[i];
    }
    if (o >= outn - 1) return false;
    out[o++] = (char)v;
  }
  out[o] = 0;
  return true;
}

// Append printf-style text to a fixed buffer without ever writing past cap.
// Returns the new offset, or cap when the buffer is full (later calls then do
// nothing). The buffer stays NUL-terminated in all cases.
static int appendf(char *buf, int cap, int o, const char *fmt, ...) {
  if (o < 0 || o >= cap) return cap;
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf + o, (size_t)(cap - o), fmt, ap);
  va_end(ap);
  if (n < 0) return o;
  if (n >= cap - o) return cap;
  return o + n;
}

static esp_err_t h_index(httpd_req_t *r) {
  if (!auth_check(r)) return ESP_OK;
  // httpd runs handlers one at a time in its server task. Keeping the page in
  // a static buffer avoids a 4 KB stack frame in a small task stack.
  static char html[4096];
  const int cap = (int)sizeof(html);
  int o = 0;
  o = appendf(html, cap, o,
    "<!doctype html><html><head><meta charset=\"utf-8\"><title>BOX3-Hub</title></head>"
    "<body><h1>BOX3-Hub files</h1><p>SD + SPIFFS downloads.</p><ul>");
  const char *roots[2] = {"/sdcard", "/spiffs"};
  for (int k = 0; k < 2; k++) {
    if (o > cap - 200) break;
    DIR *d = opendir(roots[k]);
    if (!d) {
      o = appendf(html, cap, o, "<li>%s: (no mount)</li>", roots[k]);
      continue;
    }
    o = appendf(html, cap, o, "<li><b>%s</b><ul>", roots[k]);
    struct dirent *e;
    while ((e = readdir(d))) {
      if (o > cap - 400) break;
      char full[192], esc[128], enc[256];
      // Both roots are 7 chars; the bounded format keeps full[] within bounds.
      snprintf(full, sizeof(full), "%.7s/%.183s", roots[k], e->d_name);
      if (!path_allowed(full)) continue;
      html_escape(e->d_name, esc, sizeof(esc));
      url_encode(full, enc, sizeof(enc));
      o = appendf(html, cap, o, "<li><a href=\"/dl?f=%s\">%s</a></li>", enc, esc);
    }
    closedir(d);
    o = appendf(html, cap, o, "</ul></li>");
  }
  appendf(html, cap, o,
    "</ul><p>GET /dl?f=/sdcard/x to download. TV: /sdcard/*.mjpeg, Music: /sdcard/music, IR: ir_log.csv</p></body></html>");
  httpd_resp_set_type(r, "text/html");
  return httpd_resp_send(r, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_dl(httpd_req_t *r) {
  if (!auth_check(r)) return ESP_OK;
  char q[256] = "";
  if (httpd_req_get_url_query_str(r, q, sizeof(q)) != ESP_OK) return httpd_resp_send_404(r);
  char enc_f[192] = "", f[192] = "";
  if (httpd_query_key_value(q, "f", enc_f, sizeof(enc_f)) != ESP_OK) return httpd_resp_send_404(r);
  // httpd_query_key_value returns the raw value. Decode it first, then check
  // the decoded path, so encoded "..", "%5c" or "%00" cannot slip through.
  if (!url_decode(enc_f, f, sizeof(f)) || !path_allowed(f)) {
    ESP_LOGW(TAG, "blocked download request");
    return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Forbidden path");
  }
  // Only regular files: reject directories, devices, and any special entry.
  struct stat st;
  if (stat(f, &st) != 0 || !S_ISREG(st.st_mode)) return httpd_resp_send_404(r);
  FILE *h = fopen(f, "rb");
  if (!h) return httpd_resp_send_404(r);
  httpd_resp_set_type(r, "application/octet-stream");
  char buf[1024];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), h)) > 0) {
    if (httpd_resp_send_chunk(r, buf, (int)n) != ESP_OK) {
      fclose(h);
      return ESP_FAIL;
    }
  }
  fclose(h);
  return httpd_resp_send_chunk(r, NULL, 0);
}

void webfs_init(void) {
  if (s_srv) return;
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.max_uri_handlers = 12;
  c.stack_size = 8192;
  if (httpd_start(&s_srv, &c) != ESP_OK) { s_srv = NULL; ESP_LOGW(TAG, "httpd start failed"); return; }
  httpd_uri_t iu = {.uri = "/", .method = HTTP_GET, .handler = h_index};
  httpd_uri_t id = {.uri = "/dl", .method = HTTP_GET, .handler = h_dl};
  httpd_register_uri_handler(s_srv, &iu);
  httpd_register_uri_handler(s_srv, &id);
  // LAN IP for UI screen + mDNS
  esp_netif_ip_info_t ip;
  esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (sta && esp_netif_get_ip_info(sta, &ip) == ESP_OK)
    snprintf(s_url, sizeof(s_url), "http://" IPSTR "/", IP2STR(&ip.ip));
  mdns_init();
  mdns_hostname_set("box3-hub");
  ESP_LOGI(TAG, "webfs %s (box3-hub.local) auth=%s", s_url,
           CONFIG_BOX3_WEB_USER[0] ? "on" : "off");
}
bool webfs_started(void) { return s_srv != NULL; }
const char *webfs_url(void) { return s_url; }
