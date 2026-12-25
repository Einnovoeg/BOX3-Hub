// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
// C wrapper around micro_mp3::Mp3Decoder (Apache-2.0). See mp3_stream.h.
#include "mp3_stream.h"
#include <new>
#include "micro_mp3/mp3_decoder.h"

struct mp3_stream {
  micro_mp3::Mp3Decoder dec;
};

// The runtime type is not a plain enum, so C callers cannot include the C++
// header; this wrapper translates the result codes explicitly.
static int map_result(micro_mp3::Mp3Result r) {
  switch (r) {
    case micro_mp3::MP3_OK: return MP3_STREAM_OK;
    case micro_mp3::MP3_NEED_MORE_DATA: return MP3_STREAM_NEED_MORE_DATA;
    case micro_mp3::MP3_STREAM_INFO_READY: return MP3_STREAM_INFO_READY;
    case micro_mp3::MP3_INPUT_INVALID: return MP3_STREAM_ERR_INPUT;
    case micro_mp3::MP3_ALLOCATION_FAILED: return MP3_STREAM_ERR_NOMEM;
    case micro_mp3::MP3_OUTPUT_BUFFER_TOO_SMALL: return MP3_STREAM_ERR_OUT_SMALL;
    case micro_mp3::MP3_DECODE_ERROR: return MP3_STREAM_ERR_DATA;
    case micro_mp3::MP3_STREAM_INFO_CHANGED: return MP3_STREAM_INFO_CHANGED;
  }
  return MP3_STREAM_ERR_INPUT;
}

mp3_stream_t *mp3_stream_new(void) {
  // The decoder allocates lazily on the first decode() call; the object
  // itself holds only state pointers and a few counters.
  return new (std::nothrow) mp3_stream();
}

void mp3_stream_delete(mp3_stream_t *s) { delete s; }

void mp3_stream_reset(mp3_stream_t *s) {
  if (s) s->dec.reset();
}

int mp3_stream_decode(mp3_stream_t *s, const uint8_t *in, size_t in_len,
                      int16_t *out, size_t out_bytes, size_t *consumed,
                      size_t *samples) {
  if (consumed) *consumed = 0;
  if (samples) *samples = 0;
  if (!s || !out || !consumed || !samples) return MP3_STREAM_ERR_INPUT;
  size_t used = 0, got = 0;
  micro_mp3::Mp3Result r = s->dec.decode(
      in, in_len, reinterpret_cast<uint8_t *>(out), out_bytes, used, got);
  *consumed = used;
  *samples = got;
  return map_result(r);
}

int mp3_stream_sample_rate(const mp3_stream_t *s) {
  return s ? (int)s->dec.get_sample_rate() : 0;
}

int mp3_stream_channels(const mp3_stream_t *s) {
  return s ? (int)s->dec.get_channels() : 0;
}

int mp3_stream_bitrate(const mp3_stream_t *s) {
  return s ? (int)s->dec.get_bitrate() : 0;
}
