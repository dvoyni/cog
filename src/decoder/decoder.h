// The decoders' private header: what decoder.c, which holds the registered ones and the reads, and cog's own, a file for
// each format, share (architecture.md, Decoders). No code outside this folder includes it, but audio's web/sound.c.
//
// To add a decoder: its format in cog_decoder_image_format or cog_decoder_sound_format and in decoder.c's formats of the
// same kind, its file in native/ and in web/, png.c being the shortest example of each for an image and wav.c for a
// sound, or one file here for every target, as ktx2.c is, its register call in builtins.c, and its name in build.zig's
// sources and in its decoder_names, which check-plugins checks. One over a vendored library of several files is as
// webp.c: the library in vendor.sh and, with the file in native/, in build.zig's vendor_libraries in place of its
// sources, and a header that names its symbols after cog, webp_config.h.

#ifndef COG_DECODER_H
#define COG_DECODER_H

#include "cog.h"

#include <stdio.h>

// The formats of images cog knows by their first bytes, each with a decoder of cog's, registered or not.
typedef enum cog_decoder_image_format {
    COG_DECODER_IMAGE_UNKNOWN,
    COG_DECODER_IMAGE_PNG,
    COG_DECODER_IMAGE_JPEG,
    COG_DECODER_IMAGE_WEBP,
    COG_DECODER_IMAGE_KTX2,
} cog_decoder_image_format;

cog_decoder_image_format cog_decoder_find_image_format(cog_bytes file);

// Those of sounds, apart, so that a file of either kind is never told to call the other's decoder.
typedef enum cog_decoder_sound_format {
    COG_DECODER_SOUND_UNKNOWN,
    COG_DECODER_SOUND_VORBIS,
    COG_DECODER_SOUND_MP3,
    COG_DECODER_SOUND_WAV,
} cog_decoder_sound_format;

cog_decoder_sound_format cog_decoder_find_sound_format(cog_bytes file);

// Whether file, of the format name, is no larger than an int counts, as the libraries take it; else why says so.
static inline bool cog_decoder_fits_int(cog_bytes file, const char *name, char why[COG_DECODER_WHY_SIZE]) {
    if (file.size <= INT32_MAX) return true;
    snprintf(why, COG_DECODER_WHY_SIZE, "the %s is larger than 2 GB", name);
    return false;
}

// Fills all but data of an image of straight RGBA8 pixels, width by height.
static inline void cog_decoder_describe_pixels(cog_decoded_image *image, int32_t width, int32_t height) {
    image->size = (cog_size){width, height};
    image->format = COG_GFX_FORMAT_RGBA8;
    image->mip_count = 1;
    image->data_size = (size_t)width * (size_t)height * 4;
}

// A registered decoder of images: a game's own, or cog's, which is static in its decoder's file.
typedef struct cog_registered_image_decoder {
    cog_image_decoder decoder;
    // On the web, copies what the browser keeps for a DONE image, whose data_size is set, to its data, allocated: false,
    // with why, where the browser does not give it. NULL where a read gives data itself.
    bool (*take_pixels)(cog_decoded_image *image);
    struct cog_registered_image_decoder *next; // the one asked after it: decoder.c's
} cog_registered_image_decoder;

// Registers one of cog's, asked after every decoder of the game's; one registered already stays as it is.
void cog_decoder_register_builtin_image(cog_registered_image_decoder *decoder);

// A registered decoder of sounds, likewise.
typedef struct cog_registered_sound_decoder {
    cog_sound_decoder decoder;
    struct cog_registered_sound_decoder *next; // the one asked after it: decoder.c's
} cog_registered_sound_decoder;

void cog_decoder_register_builtin_sound(cog_registered_sound_decoder *decoder);

// Whether one of cog's, not a game's own, opened stream: for audio's web/sound.c alone, which hands the browser cog's
// formats, until the decoders on the web do so themselves (https://github.com/dvoyni/cog/issues/2045) and it goes.
bool cog_decoder_is_builtin_sound(const cog_sound_stream *stream);

#endif // COG_DECODER_H
