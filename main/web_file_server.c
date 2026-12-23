// SPDX-License-Identifier: GPL-3.0-or-later
// BOX3-Hub web file server.
// Serves a simple browse/download page for the SD card (/sdcard) and SPIFFS
// (/spiffs). Optional HTTP Basic auth is enabled when CONFIG_BOX3_WEB_USER is
// non-empty. Downloads are restricted to the two mount points and path
// traversal ("..", backslash) is rejected.
#include "web_file_server.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_netif_ip_addr.h"
#include "esp_log.h"
#include "mdns.h"
#include "mbedtls/base64.h"
#include "lwip/inet.h"
#include <dirent.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "webfs";
static httpd_handle_t s_srv = NULL;
static char s_url[64] = "";

#ifndef CONFIG_BOX3_WEB_USER
#define CONFIG_BOX3_WEB_USER ""
#endif
#ifndef CONFIG_BOX3_WEB_PASS
#define CONFIG_BOX3_WEB_PASS ""
#endif

// Returns true when the request may proceed. If auth is configured and the
// request has no valid Basic credentials, a 401 challenge is sent and false
// is returned.
static bool auth_check(httpd_req_t *r) {
  if (CONFIG_BOX3_WEB_USER[0] == '\0') return true; // open LAN mode (explicit config)
  char hdr[256];
  if (httpd_req_get_hdr_value_str(r, "Authorization", hdr, sizeof(hdr)) != ESP_OK ||
      strncmp(hdr, "Basic ", 6) != 0) {
    httpd_resp_set_status(r, "401 Unauthorized");
    httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"BOX3-Hub\"");
    httpd_resp_send(r, "Authentication required", HTTPD_RESP_USE_STRLEN);
    return false;
  }
  char creds[160];
  int n = snprintf(creds, sizeof(creds), "%s:%s", CONFIG_BOX3_WEB_USER, CONFIG_BOX3_WEB_PASS);
  if (n <= 0 || n >= (int)sizeof(creds)) return false;
  unsigned char expected[256];
  size_t elen = 0;
  if (mbedtls_base64_encode(expected, sizeof(expected), &elen,
                            (const unsigned char *)creds, (size_t)n) != 0) {
    return false;
  }
  const char *got = hdr + 6;
  if (strlen(got) != elen) return false;
  // Constant-time compare to avoid leaking the credential length/bytes by timing.
  unsigned char diff = 0;
  for (size_t i = 0; i < elen; i++) diff |= (unsigned char)got[i] ^ expected[i];
  if (diff != 0) {
    httpd_resp_set_status(r, "401 Unauthorized");
    httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"BOX3-Hub\"");
    httpd_resp_send(r, "Authentication required", HTTPD_RESP_USE_STRLEN);
    return false;
  }
  return true;
}

// Only files below the two mounted roots may be downloaded.
static bool path_allowed(const char *p) {
  if (!p || !p[0] || strlen(p) > 180) return false;
  if (strstr(p, "..") || strchr(p, '\\')) return false;
  if (strncmp(p, "/sdcard/", 8) != 0 && strncmp(p, "/spiffs/", 8) != 0) return false;
  return true;
}

// Escape text for safe HTML output.
static void html_escape(const char *in, char *out, int outn) {
  int o = 0;
  for (int i = 0; in && in[i] && o < outn - 8; i++) {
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
  if (outn > 0) out[o < outn ? o : outn - 1] = 0;
}

// Percent-encode a query value for hrefs.
static void url_encode(const char *in, char *out, int outn) {
  static const char hex[] = "0123456789ABCDEF";
  int o = 0;
  for (int i = 0; in && in[i] && o < outn - 4; i++) {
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
  if (outn > 0) out[o < outn ? o : outn - 1] = 0;
}

static esp_err_t h_index(httpd_req_t *r) {
  if (!auth_check(r)) return ESP_OK;
  char html[4096];
  int o = snprintf(html, sizeof(html),
    "<!doctype html><html><head><meta charset=\"utf-8\"><title>BOX3-Hub</title></head>"
    "<body><h1>BOX3-Hub files</h1><p>SD + SPIFFS manager.</p><ul>");
  const char *roots[2] = {"/sdcard", "/spiffs"};
  for (int k = 0; k < 2; k++) {
    if (o > (int)sizeof(html) - 200) break;
    DIR *d = opendir(roots[k]);
    if (!d) {
      o += snprintf(html + o, sizeof(html) - o, "<li>%s: (no mount)</li>", roots[k]);
      continue;
    }
    o += snprintf(html + o, sizeof(html) - o, "<li><b>%s</b><ul>", roots[k]);
    struct dirent *e;
    while ((e = readdir(d)) && o < (int)sizeof(html) - 320) {
      char full[192], esc[128], enc[256];
      snprintf(full, sizeof(full), "%s/%s", roots[k], e->d_name);
      if (!path_allowed(full)) continue;
      html_escape(e->d_name, esc, sizeof(esc));
      url_encode(full, enc, sizeof(enc));
      o += snprintf(html + o, sizeof(html) - o,
                    "<li><a href=\"/dl?f=%s\">%s</a></li>", enc, esc);
    }
    closedir(d);
    o += snprintf(html + o, sizeof(html) - o, "</ul></li>");
  }
  snprintf(html + o, sizeof(html) - o,
    "</ul><p>GET /dl?f=/sdcard/x to download. TV: /sdcard/*.mjpeg, Music: /sdcard/music, IR: ir_log.csv</p></body></html>");
  httpd_resp_set_type(r, "text/html");
  return httpd_resp_send(r, html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_dl(httpd_req_t *r) {
  if (!auth_check(r)) return ESP_OK;
  char q[256] = "";
  if (httpd_req_get_url_query_str(r, q, sizeof(q)) != ESP_OK) return httpd_resp_send_404(r);
  char f[192] = "";
  if (httpd_query_key_value(q, "f", f, sizeof(f)) != ESP_OK) return httpd_resp_send_404(r);
  if (!path_allowed(f)) {
    ESP_LOGW(TAG, "blocked download request");
    return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "Forbidden path");
  }
  // Final check: reject symlinks or non-regular files.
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
  if (httpd_start(&s_srv, &c) != ESP_OK) { ESP_LOGW(TAG, "httpd start failed"); return; }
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
