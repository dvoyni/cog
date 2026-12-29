// The decoders' private header: what decoder.c, which holds the registered ones and the reads, and cog's own, a file for
// each format, share (architecture.md, Decoders). No code outside this folder includes it.
//
// To add a decoder: its format in cog_decoder_image_format or cog_decoder_sound_format and in decoder.c's formats of the
// same kind, its file in native/ and in web/, png.c being the shortest example of each for an image and wav.c for a
// sound, or one file here for every target, as ktx2.c is, its register call in builtins.c, and its name in build.zig's
// sources and in its decoder_names, which check-plugins checks. An image's has read_header too, in image_headers.h,
// which its two files share. One over a vendored library of several files is as
// webp.c: the library in vendor.sh and, with the file in native/, in build.zig's vendor_libraries in place of its
// sources, and a header that names its symbols after cog, webp_config.h, or opus_config.h, whose library has each
// CPU's SIMD in files of its own.

#ifndef COG_DECODER_H
#define COG_DECODER_H

#include "cog.h"
#include "decoder/memory.h"

#include <stdio.h>
#include <string.h>

// Whether file holds text, unterminated, at offset.
static inline bool cog_decoder_holds_at(cog_bytes file, size_t offset, const char *text) {
    const size_t length = strlen(text);
    return file.size >= offset + length && !memcmp((const char *)file.ptr + offset, text, length);
}

// The number of size bytes, 8 at most, at offset, 0 where the file ends before it.
static inline uint64_t cog_decoder_read_number(cog_bytes file, size_t offset, size_t size, bool is_big_endian) {
    if (offset > file.size || file.size - offset < size) return 0;
    const uint8_t *bytes = (const uint8_t *)file.ptr + offset;
    uint64_t number = 0;
    for (size_t i = 0; i < size; i++) number = number << 8 | bytes[is_big_endian ? i : size - 1 - i];
    return number;
}

static inline uint32_t cog_decoder_read_byte(cog_bytes file, size_t offset) {
    return (uint32_t)cog_decoder_read_number(file, offset, 1, false);
}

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
    COG_DECODER_SOUND_OPUS,
    COG_DECODER_SOUND_VORBIS,
    COG_DECODER_SOUND_MP3,
    COG_DECODER_SOUND_WAV,
    COG_DECODER_SOUND_CONTAINER, // a WebM or an MP4, which cog has no decoder of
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
    // Sets header's size from file's, decoding nothing, and the rest where the image is not RGBA8 pixels, as header says
    // of it before: false for another format's file, or one whose header is broken or cut short (image_headers.h). NULL
    // for a game's own.
    bool (*read_header)(cog_bytes file, cog_decoder_image_header *header);
    struct cog_registered_image_decoder *next; // the one asked after it: decoder.c's
} cog_registered_image_decoder;

// Registers one of cog's, asked after every decoder of the game's; one registered already stays as it is.
void cog_decoder_register_builtin_image(cog_registered_image_decoder *decoder);

// Reads file through that decoder alone, registered or not, as cog_decoder_read_image does through the first that takes it.
cog_decoder_answer cog_decoder_read_image_by(const cog_registered_image_decoder *registered, cog_bytes file,
                                             cog_decoded_image *image);

// How the browser reads whole sounds on the web, web/sound.c's: it keeps what it decoded as browser_sound, from the first
// read until the samples are taken or the release.
typedef struct cog_browser_sounds {
    // Reads file, of the format name, as a decoder's read of an image does, setting browser_sound at the first call, and
    // why where it answers BROKEN.
    cog_decoder_answer (*read)(cog_bytes file, const char *name, uint32_t *browser_sound, char why[COG_DECODER_WHY_SIZE]);
    // Copies a DONE sound's samples to samples, allocated here, at the rate the browser decoded them at, which sound
    // tells from then on with their channels and number. The browser still keeps its own. False, with why, where memory
    // does not hold them.
    bool (*copy_samples)(cog_decoded_sound *sound);
    void (*release)(uint32_t browser_sound);
} cog_browser_sounds;

// A registered decoder of sounds, likewise.
typedef struct cog_registered_sound_decoder {
    cog_sound_decoder decoder;
    // On the web, for cog's own, the browser, which reads a whole sound once decoder has opened it for its header. NULL
    // where a whole read reads the stream to its end.
    const cog_browser_sounds *browser;
    struct cog_registered_sound_decoder *next; // the one asked after it: decoder.c's
} cog_registered_sound_decoder;

void cog_decoder_register_builtin_sound(cog_registered_sound_decoder *decoder);

#endif // COG_DECODER_H
