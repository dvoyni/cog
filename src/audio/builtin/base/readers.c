// miniaudio's MP3 and WAV decoders and stb_vorbis, compiled into cog with
// internal linkage, so that a game with its own copies links without a clash
// (architecture.md, Libraries); miniaudio's engine and devices compile apart,
// in miniaudio.c. Internal linkage reaches no other file, so the audio code
// that calls them belongs in this one, at its end: the readers sounds and
// streams are decoded by (base.h). Both allocate through cog's allocator
// (architecture.md, Errors).

#if defined(__wasm__)
// libc's assert prints through WASI, which game.wasm never imports (architecture.md, Build), so on the web the
// libraries' own checks are left out, as in a release build.
#define NDEBUG
#endif

#include "cog.h"
#include "core/api.h"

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

#if defined(__wasm__)
// cog decodes from memory, but the decoders' tables name their file calls too, and libc's fopen would import from
// WASI, which game.wasm never does (architecture.md, Build): on the web it opens nothing, so libc's other file calls,
// which reach WASI only through what fopen opens, import nothing either. The standard header that declares it was
// included above, so the macro reaches only the libraries' calls.
#include <errno.h>
static FILE *open_no_file(const char *, const char *) {
    errno = ENOENT;
    return nullptr;
}
#define fopen(path, mode) open_no_file((path), (mode))
#endif

#define STB_VORBIS_HEADER_ONLY
#define extern static
#include "stb_vorbis.c"
#undef extern
#undef STB_VORBIS_HEADER_ONLY

#define MA_API static
// The WAV and MP3 decoders alone, from memory: no device, engine or node graph.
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
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

// stb_vorbis calls malloc's family by name, with no switch to replace them.
// The standard headers that declare them were included above, so these
// macros reach only its calls.
#define malloc(size) core_api->alloc(size)
#define realloc(ptr, size) core_api->realloc((ptr), (size))
#define free(ptr) core_api->free(ptr)
#include "stb_vorbis.c"
#undef malloc
#undef realloc
#undef free

// ---- cog's code calling them.

#include "audio/builtin/base/base.h"

#include <string.h>

// ---- Readers: miniaudio's decoders, its Vorbis one stb_vorbis's, for Ogg Vorbis by its first page's capture pattern,
// and its WAV then its MP3 one for the rest, each of which takes only its own format's bytes.

struct cog_audio_reader {
    ma_decoder decoder;
    uint32_t channels;
    const char *name; // the format's, in why
};

static bool open_decoder(cog_audio_reader *reader, const void *file, size_t size, ma_encoding_format encoding,
                         cog_audio_format *format) {
    ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
    config.encodingFormat = encoding;
    if (ma_decoder_init_memory(file, size, &config, &reader->decoder) != MA_SUCCESS) return false;
    ma_uint32 channels, sample_rate;
    ma_decoder_get_data_format(&reader->decoder, nullptr, &channels, &sample_rate, nullptr, 0);
    if (channels > 2) {
        // The pan law has two sides, so the decoder mixes more channels down to them.
        ma_decoder_uninit(&reader->decoder);
        config.channels = channels = 2;
        if (ma_decoder_init_memory(file, size, &config, &reader->decoder) != MA_SUCCESS) return false;
    }
    ma_uint64 length = 0;
    if (format) {
        ma_decoder_get_length_in_pcm_frames(&reader->decoder, &length);
        // stb_vorbis gives 0 for a file whose last page it cannot find.
        if (!length && encoding == ma_encoding_format_vorbis) {
            ma_decoder_uninit(&reader->decoder);
            return false;
        }
        *format = (cog_audio_format){channels, sample_rate, length};
    }
    static const char *const names[] = {
        [ma_encoding_format_wav] = "WAV", [ma_encoding_format_mp3] = "MP3", [ma_encoding_format_vorbis] = "Ogg Vorbis"};
    reader->channels = channels;
    reader->name = names[encoding];
    return true;
}

cog_audio_reader *cog_audio_reader_open(const void *file, size_t size, cog_audio_format *format,
                                        char why[cog_audio_why_size]) {
    cog_audio_reader *reader = core_api->alloc(sizeof *reader);
    bool ogg = size >= 4 && memcmp(file, "OggS", 4) == 0;
    if (ogg ? open_decoder(reader, file, size, ma_encoding_format_vorbis, format)
            : open_decoder(reader, file, size, ma_encoding_format_wav, format) ||
                  open_decoder(reader, file, size, ma_encoding_format_mp3, format))
        return reader;
    core_api->free(reader);
    snprintf(why, cog_audio_why_size, "not Ogg Vorbis, MP3 or WAV");
    return nullptr;
}

bool cog_audio_reader_read(cog_audio_reader *reader, float *out, uint64_t frames, uint64_t *read,
                           char why[cog_audio_why_size]) {
    *read = 0;
    while (*read < frames) {
        ma_uint64 got = 0;
        ma_result result =
            ma_decoder_read_pcm_frames(&reader->decoder, out + *read * reader->channels, frames - *read, &got);
        *read += got;
        if (result == MA_AT_END || (result == MA_SUCCESS && !got)) break;
        if (result != MA_SUCCESS) {
            snprintf(why, cog_audio_why_size, "the %s file does not decode: %s", reader->name,
                     ma_result_description(result));
            return false;
        }
    }
    return true;
}

bool cog_audio_reader_rewind(cog_audio_reader *reader) {
    return ma_decoder_seek_to_pcm_frame(&reader->decoder, 0) == MA_SUCCESS;
}

void cog_audio_reader_close(cog_audio_reader *reader) {
    ma_decoder_uninit(&reader->decoder);
    core_api->free(reader);
}
