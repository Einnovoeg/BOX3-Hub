/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Shared buffer allocation for the scanner (scan.c) and the PSS search (pss.c).
 *
 * Large search buffers go to PSRAM when the board has it, so they do not
 * fragment the small internal heap that the radio and task stacks need on the
 * ESP32-S3. If no PSRAM is present or it is full, the allocation falls back to
 * internal RAM. The buffers are 16-byte aligned: the S3 FFT kernel does 64-bit
 * loads and needs at least 8-byte alignment.
 *
 * pss.c is also built on the PC, where esp_heap_caps.h does not exist and the
 * heap is the C library's; ESP_PLATFORM keeps that build working with the
 * standard aligned_alloc(). Sizes must be a multiple of 16 for that call. */
#ifndef SCAN_ALLOC_H_
#define SCAN_ALLOC_H_

#include <stddef.h>
#include <stdlib.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

static inline void *scan_buf_alloc(size_t bytes)
{
#ifdef ESP_PLATFORM
	/* heap_caps_aligned_alloc() returns NULL when no heap has the requested
	 * capability, so PSRAM needs no separate presence check. */
	void *p = heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
	if (!p) p = heap_caps_aligned_alloc(16, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
	return p;
#else
	return aligned_alloc(16, bytes);
#endif
}

#endif
