// SPDX-License-Identifier: AGPL-3.0-or-later
// BOX3-Hub firmware — Copyright (C) 2026 Einnovoeg and contributors
#pragma once
#include <stddef.h>
#include <stdint.h>
// C interface to the micro_mp3 streaming MP3 decoder (Apache-2.0, forked
// from PacketVideo OpenCore). The decoder is C++ so it is wrapped here for
// the C radio task. It accepts arbitrary byte chunks, finds frame sync, skips
// ID3 tags and resynchronizes after corrupt frames.
//
// Always pass an output buffer of at least MP3_STREAM_PCM_BYTES (4608 bytes)
// so every call returns a whole MP3 frame (max 1152 samples per channel).
// After decode() returns, advance the input pointer by *consumed bytes.

#define MP3_STREAM_PCM_BYTES 4608

// Return codes (same values as micro_mp3::Mp3Result).
enum {
  MP3_STREAM_OK = 0,              // decode succeeded; check *samples
  MP3_STREAM_NEED_MORE_DATA = 1,  // partial frame kept; pass more input
  MP3_STREAM_INFO_READY = 2,      // first header parsed; no PCM yet, call again
  MP3_STREAM_ERR_INPUT = -1,      // invalid arguments
  MP3_STREAM_ERR_NOMEM = -2,      // decoder allocation failed
  MP3_STREAM_ERR_OUT_SMALL = -3,  // output buffer smaller than one frame
  MP3_STREAM_ERR_DATA = -4,       // corrupt frame skipped (recoverable)
  MP3_STREAM_INFO_CHANGED = -5,   // sample rate/channels changed; no PCM yet
};

typedef struct mp3_stream mp3_stream_t;

#ifdef __cplusplus
extern "C" {
#endif

mp3_stream_t *mp3_stream_new(void);
void mp3_stream_delete(mp3_stream_t *s);
void mp3_stream_reset(mp3_stream_t *s);

// Decode from `in` (`in_len` bytes) into `out`. `*consumed` bytes of input
// were used; `*samples` PCM samples per channel were written (interleaved
// 16-bit signed when channels == 2).
int mp3_stream_decode(mp3_stream_t *s, const uint8_t *in, size_t in_len,
                      int16_t *out, size_t out_bytes, size_t *consumed,
                      size_t *samples);

int mp3_stream_sample_rate(const mp3_stream_t *s); // Hz, 0 before first header
int mp3_stream_channels(const mp3_stream_t *s);    // 1 or 2, 0 before first header
int mp3_stream_bitrate(const mp3_stream_t *s);     // kbit/s, 0 before first frame

#ifdef __cplusplus
}
#endif
