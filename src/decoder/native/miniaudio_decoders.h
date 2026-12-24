// miniaudio's MP3 and WAV decoders, compiled with internal linkage into each decoder that includes this, mp3.c and wav.c,
// once it has left the other's format out, so that each links that format's code alone and a game with its own copy links
// without a clash (architecture.md, Decoders and Libraries). They are called directly, ma_dr_mp3_* and ma_dr_wav_*, with
// none of the rest of miniaudio, allocate through cog's allocator (architecture.md, Errors) and decode from memory only.

#pragma once

#include "cog.h"
#include "core/api.h"
#include "decoder/decoder.h"

#define MA_API static
#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_FLAC
// Allocations go through the registered core, so a wrapper of its alloc, realloc and free sees them.
#define MA_MALLOC(size) core_api->alloc(size)
#define MA_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define MA_FREE(ptr) core_api->free(ptr)
#define MA_DR_WAV_MALLOC(size) core_api->alloc(size)
#define MA_DR_WAV_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define MA_DR_WAV_FREE(ptr) core_api->free(ptr)
#define MA_DR_MP3_MALLOC(size) core_api->alloc(size)
#define MA_DR_MP3_REALLOC(ptr, size) core_api->realloc((ptr), (size))
#define MA_DR_MP3_FREE(ptr) core_api->free(ptr)
// Its own checks are cog's, since libc's assert prints through WASI, which game.wasm never imports (architecture.md, Build).
#define MA_ASSERT(condition) COG_ASSERT(condition)
#define MA_DR_WAV_ASSERT(condition) COG_ASSERT(condition)
#define MA_DR_MP3_ASSERT(condition) COG_ASSERT(condition)
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
