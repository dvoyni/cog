// The decoders' web private header: how the browser reads a format, which each decoder of the web's names its own
// format to (architecture.md, Decoders: On the web).

#ifndef COG_DECODER_WEB_H
#define COG_DECODER_WEB_H

#include "cog.h"
#include "decoder/decoder.h"

// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

// What the browser decodes, an image or a sound, by the number its start gives, from 1, until it is let go of (decode.c).
//
// Asks how the decode of a file of the format name has got, or where the game may be suspended, as under cog_test_run,
// waits for it in place, so that a read ends in the step it starts in, as natively: WORKING; DONE, with two numbers its
// start tells in size; or BROKEN, with the browser's reason in why.
cog_decoder_answer cog_decoder_web_poll(uint32_t decode, const char *name, int32_t size[2], char why[COG_DECODER_WHY_SIZE]);

// Lets go of it, decoded or not yet.
COG_JS("decoder_release") void cog_decoder_web_release(uint32_t decode);

// How many are kept: for tests.
COG_JS("decoder_count") uint32_t cog_decoder_web_count(void);

// A format of images the browser decodes: its decoder's payload.
typedef struct cog_decoder_web_format {
    cog_decoder_image_format format;
    const char *name; // "PNG"
    const char *type; // its MIME type, "image/png"
} cog_decoder_web_format;

// A decoder of that format, a file's static cog_registered_image_decoder, by image.c's functions below.
#define COG_DECODER_WEB_IMAGE(web_format, web_name, web_type)                                                          \
    {                                                                                                                  \
        .decoder = {.name = (web_name),                                                                                \
                    .payload = &(cog_decoder_web_format){(web_format), (web_name), (web_type)},                        \
                    .read = cog_decoder_web_read_image,                                                                \
                    .release = cog_decoder_web_release_image},                                                         \
        .take_pixels = cog_decoder_web_take_pixels,                                                                    \
    }

// The browser keeps what it decoded, image->browser_image, from the first call until the pixels are taken or the
// release.
cog_decoder_answer cog_decoder_web_read_image(void *payload, cog_bytes file, cog_decoded_image *image);
bool cog_decoder_web_take_pixels(cog_decoded_image *image);
void cog_decoder_web_release_image(void *payload, cog_decoded_image *image);

// ---- Sounds (sound.c): opened by cog's reader of their headers, and read whole by the browser. A stream is read on by
// cog's own decoder, until the browser's takes its place.

typedef struct cog_decoder_web_sound_format {
    cog_decoder_sound_format format;
    // Its header's reader, headers.c's: sets file's channels and sample_rate, and frame_count but where it is there
    // already; false where the file is broken, why set where there is more to say.
    bool (*read_header)(cog_bytes file, cog_sound_stream *stream);
    const cog_sound_decoder *streams;
} cog_decoder_web_sound_format;

// A decoder of that format, a file's static cog_registered_sound_decoder, web_name its name and web_streams cog's own.
#define COG_DECODER_WEB_SOUND(web_format, web_name, web_read_header, web_streams)                                      \
    {                                                                                                                  \
        .decoder = {.name = web_name,                                                                                  \
                    .payload = &(cog_decoder_web_sound_format){(web_format), (web_read_header), &(web_streams)},       \
                    .open = cog_decoder_web_open_sound,                                                                \
                    .read = cog_decoder_web_read_stream,                                                               \
                    .rewind = cog_decoder_web_rewind_stream,                                                           \
                    .close = cog_decoder_web_close_stream},                                                            \
        .browser = &cog_decoder_web_sounds,                                                                            \
    }

cog_decoder_answer cog_decoder_web_open_sound(void *payload, cog_bytes file, cog_sound_stream *stream);
cog_decoder_answer cog_decoder_web_read_stream(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                               uint32_t *out_frames);
bool cog_decoder_web_rewind_stream(void *payload, cog_sound_stream *stream);
void cog_decoder_web_close_stream(void *payload, cog_sound_stream *stream);
extern const cog_browser_sounds cog_decoder_web_sounds;

// The readers of headers (headers.c), which decode nothing: Ogg's Vorbis and Opus; an MP3; and a WAV, a RIFX, an RF64, a
// Wave64 or an AIFF. An Ogg Opus's rate and frames are 48 kHz's, as it is decoded.
bool cog_decoder_web_read_ogg_header(cog_bytes file, cog_sound_stream *stream);
bool cog_decoder_web_read_mp3_header(cog_bytes file, cog_sound_stream *stream);
bool cog_decoder_web_read_wav_header(cog_bytes file, cog_sound_stream *stream);

#endif // COG_DECODER_WEB_H
