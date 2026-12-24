// Ogg Vorbis, read by stb_vorbis, compiled here with internal linkage, so that a game with its own copy links without a
// clash (architecture.md, Decoders and Libraries). It allocates through cog's allocator (architecture.md, Errors) and
// decodes from memory only.

#if defined(__wasm__) && !defined(NDEBUG)
// libc's assert prints through WASI, which game.wasm never imports (architecture.md, Build), so on the web the library's
// own checks are left out, as in a release build.
#define NDEBUG
#endif

#include "cog.h"
#include "core/api.h"
#include "decoder/decoder.h"

// What stb_vorbis includes, included first, so that the macros below reach its own code alone.
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <malloc.h>
#endif
#if defined(__wasi__)
#include <alloca.h> // stb_vorbis includes it only on Linux
#endif

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_INTEGER_CONVERSION
#define STB_VORBIS_NO_COMMENTS

// stb_vorbis has no switch for internal linkage. Its header part declares the API extern, so it is read with extern
// meaning static, and the definitions that follow keep that linkage.
#define STB_VORBIS_HEADER_ONLY
#define extern static
#include "stb_vorbis.c"
#undef extern
#undef STB_VORBIS_HEADER_ONLY

// It calls malloc's family by name, with no switch to replace them.
#define malloc(size) core_api->alloc(size)
#define realloc(ptr, size) core_api->realloc((ptr), (size))
#define free(ptr) core_api->free(ptr)
#include "stb_vorbis.c"
#undef malloc
#undef realloc
#undef free

// error is one of stb_vorbis's STBVorbisError.
static cog_decoder_answer explain_error(int error, cog_sound_stream *stream) {
    snprintf(stream->why, sizeof stream->why, "the Ogg Vorbis does not decode: stb_vorbis's error %d", error);
    return COG_DECODER_BROKEN;
}

static cog_decoder_answer open_vorbis(void *, cog_bytes file, cog_sound_stream *stream) {
    if (cog_decoder_find_sound_format(file) != COG_DECODER_SOUND_VORBIS) return COG_DECODER_NOT_MINE;
    if (!cog_decoder_fits_int(file, "Ogg Vorbis", stream->why)) return COG_DECODER_BROKEN;
    // Each open writes stb_vorbis's one table of checksums again, the same values, so opens at once do no harm.
    int error = 0;
    stb_vorbis *vorbis = stb_vorbis_open_memory(file.ptr, (int)file.size, &error, nullptr);
    if (!vorbis) return explain_error(error, stream);
    stream->state = vorbis;
    const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    stream->channels = (uint32_t)info.channels;
    stream->sample_rate = info.sample_rate;
    if (stream->frame_count) return COG_DECODER_DONE;
    // The last page tells it: 0 with an error where there is none to be found.
    stream->frame_count = (uint64_t)stb_vorbis_stream_length_in_samples64(vorbis);
    error = stb_vorbis_get_error(vorbis);
    return stream->frame_count || !error ? COG_DECODER_DONE : explain_error(error, stream);
}

static cog_decoder_answer read_vorbis(void *, cog_sound_stream *stream, float *out, uint32_t frames,
                                      uint32_t *out_frames) {
    stb_vorbis *vorbis = stream->state;
    const uint32_t most = INT32_MAX / stream->channels;
    const uint32_t floats = (frames < most ? frames : most) * stream->channels;
    *out_frames = (uint32_t)stb_vorbis_get_samples_float_interleaved(vorbis, (int)stream->channels, out, (int)floats);
    // After the last frame an error is only what follows the sound in the file, such as a tag.
    const int error = stb_vorbis_get_error(vorbis);
    if (!error || (uint64_t)stb_vorbis_get_playback_sample_offset64(vorbis) >= stream->frame_count) return COG_DECODER_DONE;
    return explain_error(error, stream);
}

static bool rewind_vorbis(void *, cog_sound_stream *stream) {
    return stb_vorbis_seek_start(stream->state);
}

static void close_vorbis(void *, cog_sound_stream *stream) {
    stb_vorbis_close(stream->state);
}

static cog_registered_sound_decoder vorbis_decoder = {.decoder = {.name = "Ogg Vorbis",
                                                                  .open = open_vorbis,
                                                                  .read = read_vorbis,
                                                                  .rewind = rewind_vorbis,
                                                                  .close = close_vorbis}};

#if !defined(__wasm__) // web/vorbis.c's there
void cog_decoder_register_vorbis(void) {
    cog_decoder_register_builtin_sound(&vorbis_decoder);
}
#endif
