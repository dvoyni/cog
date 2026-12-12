// miniaudio, with its MP3 and WAV decoders and stb_vorbis, compiled into cog
// with internal linkage, so that a game with its own copies links without a
// clash (architecture.md, Libraries). Internal linkage reaches no other file,
// so the audio code that calls them belongs in this one.

// stb_vorbis has no switch for internal linkage. Its header part declares the
// API extern, so it is read with extern meaning static, and the definitions
// that follow miniaudio keep that linkage. The standard headers that part
// includes come first, so that the macro never reaches them.
#include <stdint.h>
#include <stdio.h>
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
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include "stb_vorbis.c"
