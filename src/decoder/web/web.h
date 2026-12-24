// The decoders' web private header: how the browser reads a format, which each decoder of the web's names its own
// format to (architecture.md, Decoders: On the web).

#ifndef COG_DECODER_WEB_H
#define COG_DECODER_WEB_H

#include "cog.h"
#include "decoder/decoder.h"

// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]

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

#endif // COG_DECODER_WEB_H
