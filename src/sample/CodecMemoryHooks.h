// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#if defined(MARBLS_TRACK_CODEC_MEMORY)
#include <stdlib.h>
#include <stdint.h>
#include <ogg/os_types.h>
#ifdef __cplusplus
extern "C" {
#endif
void* marbls_codec_malloc(size_t);
void* marbls_codec_calloc(size_t,size_t);
void* marbls_codec_realloc(void*,size_t);
void marbls_codec_free(void*);
#ifdef __cplusplus
}
#endif
#undef _ogg_malloc
#undef _ogg_calloc
#undef _ogg_realloc
#undef _ogg_free
#define _ogg_malloc marbls_codec_malloc
#define _ogg_calloc marbls_codec_calloc
#define _ogg_realloc marbls_codec_realloc
#define _ogg_free marbls_codec_free
#if defined(MARBLS_FLAC_MEMORY)
#define malloc marbls_codec_malloc
#define calloc marbls_codec_calloc
#define realloc marbls_codec_realloc
#define free marbls_codec_free
#endif
#endif
