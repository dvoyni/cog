// miniaudio, with its MP3 and WAV decoders and stb_vorbis, compiled into cog
// with internal linkage, so that a game with its own copies links without a
// clash (architecture.md, Libraries). Internal linkage reaches no other file,
// so the audio code that calls them belongs in this one. Both allocate through
// cog's allocator (architecture.md, Errors).

#include "cog.h"

// stb_vorbis has no switch for internal linkage. Its header part declares the
// API extern, so it is read with extern meaning static, and the definitions
// that follow miniaudio keep that linkage. The standard headers that part
// includes come first, so that the macro never reaches them, nor the ones
// below that give stb_vorbis cog's allocator.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <malloc.h> // stb_vorbis includes it on Windows
#endif
#if defined(__wasi__)
#include <alloca.h> // stb_vorbis includes it only on Linux
#endif

#define STB_VORBIS_HEADER_ONLY
#define extern static
#include "stb_vorbis.c"
#undef extern
#undef STB_VORBIS_HEADER_ONLY

#define MA_API static
#if defined(__APPLE__)
// Frameworks loaded at run time may fail Apple's notarization, so they are
// linked (architecture.md, Platform code).
#define MA_NO_RUNTIME_LINKING
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE && !defined(__OBJC__)
#error "miniaudio's iOS build compiles from ios/miniaudio.m, as Objective-C"
#endif
#endif
#if defined(__wasm__)
// The browser plays the sound; on the web only the decoders run here
// (architecture.md, External libraries).
#define MA_NO_DEVICE_IO
#define MA_NO_THREADING
#endif
#define MA_MALLOC(size) cog_alloc(size)
#define MA_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_FREE(ptr) cog_free(ptr)
#define MA_DR_WAV_MALLOC(size) cog_alloc(size)
#define MA_DR_WAV_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_WAV_FREE(ptr) cog_free(ptr)
#define MA_DR_FLAC_MALLOC(size) cog_alloc(size)
#define MA_DR_FLAC_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_FLAC_FREE(ptr) cog_free(ptr)
#define MA_DR_MP3_MALLOC(size) cog_alloc(size)
#define MA_DR_MP3_REALLOC(ptr, size) cog_realloc((ptr), (size))
#define MA_DR_MP3_FREE(ptr) cog_free(ptr)
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

// stb_vorbis calls malloc's family by name, with no switch to replace them.
// The standard headers that declare them were included above, so these
// macros reach only its calls.
#define malloc(size) cog_alloc(size)
#define realloc(ptr, size) cog_realloc((ptr), (size))
#define free(ptr) cog_free(ptr)
#include "stb_vorbis.c"
