// The registered decoders, and the reads through them (api.md, decoder; architecture.md, Decoders). It names no decoder:
// each of cog's is named by its own register function alone, so a static or web game links only those it registers.
//
// The list is the system's malloc's, never cog's allocator's, and its errors go through core's builtin by name, as the
// registry's do, since a game may register before core is. It lasts the process. Registering happens on main()'s thread
// alone, before cog_run starts any other, so a read walks it with no lock.

#include "decoder/decoder.h"
#include "cog.h"
#include "core/api.h"
#include "core/builtin/core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- The formats cog knows

static bool starts_with(cog_bytes file, const uint8_t *start, size_t size) {
    return file.size >= size && !memcmp(file.ptr, start, size);
}

static bool is_png(cog_bytes file) {
    return starts_with(file, (const uint8_t[]){0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, 8);
}

static bool is_jpeg(cog_bytes file) {
    return starts_with(file, (const uint8_t[]){0xff, 0xd8, 0xff}, 3);
}

static bool is_webp(cog_bytes file) {
    // RIFF, 4 bytes of size, and WEBP: a WAV starts with RIFF too.
    return file.size >= 12 && !memcmp(file.ptr, "RIFF", 4) && !memcmp((const char *)file.ptr + 8, "WEBP", 4);
}

// A format told by its first bytes, and what names it where no registered decoder takes it.
typedef struct image_format {
    bool (*matches)(cog_bytes file);
    const char *name; // with its article
    const char *call; // which registers cog's decoder of it
} image_format;

static const image_format image_formats[] = {
    [COG_DECODER_IMAGE_PNG] = {is_png, "a PNG", "cog_decoder_register_png"},
    [COG_DECODER_IMAGE_JPEG] = {is_jpeg, "a JPEG", "cog_decoder_register_jpeg"},
    [COG_DECODER_IMAGE_WEBP] = {is_webp, "a WebP", "cog_decoder_register_webp"},
};

cog_decoder_image_format cog_decoder_find_image_format(cog_bytes file) {
    for (size_t i = COG_DECODER_IMAGE_UNKNOWN + 1; i < sizeof image_formats / sizeof *image_formats; i++)
        if (image_formats[i].matches(file)) return (cog_decoder_image_format)i;
    return COG_DECODER_IMAGE_UNKNOWN;
}

// ---- Registering

// The decoders of images in the order they are asked: the game's own, then cog's, which start at *first_builtin.
static cog_registered_image_decoder *first_image_decoder;
static cog_registered_image_decoder **first_builtin = &first_image_decoder;

void cog_decoder_register_image(const cog_image_decoder *decoder) {
    if (!decoder || !decoder->name || !decoder->read) {
        core_fail_at_call(__func__, "%s is NULL", !decoder ? "decoder" : !decoder->name ? "decoder->name" : "decoder->read");
        return;
    }
    cog_registered_image_decoder *own = malloc(sizeof *own);
    if (!own) {
        core_log(COG_LOG_FATAL, "%s: out of memory: %zu bytes", __func__, sizeof *own);
        abort(); // core_log has aborted already; this tells the compiler so
    }
    *own = (cog_registered_image_decoder){.decoder = *decoder, .next = *first_builtin};
    *first_builtin = own;
    first_builtin = &own->next;
}

void cog_decoder_register_builtin_image(cog_registered_image_decoder *decoder) {
    cog_registered_image_decoder **end = first_builtin;
    for (; *end; end = &(*end)->next)
        if (*end == decoder) return;
    *end = decoder;
}

// ---- Reading

void cog_decoder_release_image(cog_decoded_image *image) {
    const cog_registered_image_decoder *registered = image->decoder;
    if (registered) {
        if (registered->decoder.release) registered->decoder.release(registered->decoder.payload, image);
        core_api->free(image->data);
    }
    *image = (cog_decoded_image){};
}

// What a read gives once a decoder has found the file broken: nothing but why.
static cog_decoder_answer end_broken(const cog_registered_image_decoder *registered, cog_decoded_image *image) {
    char why[COG_DECODER_WHY_SIZE];
    if (image->why[0]) memcpy(why, image->why, sizeof why);
    else snprintf(why, sizeof why, "the %s does not decode", registered->decoder.name);
    cog_decoder_release_image(image);
    memcpy(image->why, why, sizeof why);
    return COG_DECODER_BROKEN;
}

cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image) {
    if (!file.ptr || !file.size) {
        snprintf(image->why, sizeof image->why, "the file is empty");
        return COG_DECODER_NOT_MINE;
    }
    // One still working is asked again, and no other: what it worked on is its own, so it cannot disown it now.
    const bool is_working = image->decoder != nullptr;
    const cog_registered_image_decoder *registered = is_working ? image->decoder : first_image_decoder;
    for (; registered; registered = registered->next) {
        image->decoder = registered;
        image->why[0] = '\0'; // what a failed cog_decoder_take_pixels left is not the decoder's reason
        cog_decoder_answer answer = registered->decoder.read(registered->decoder.payload, file, image);
        if (answer == COG_DECODER_BROKEN || (is_working && answer == COG_DECODER_NOT_MINE))
            return end_broken(registered, image);
        if (answer != COG_DECODER_NOT_MINE) return answer;
    }
    image->decoder = nullptr;
    const image_format *format = &image_formats[cog_decoder_find_image_format(file)];
    if (format->call)
        snprintf(image->why, sizeof image->why, "no registered decoder takes %s: call %s", format->name, format->call);
    else snprintf(image->why, sizeof image->why, "no registered decoder takes the file");
    return COG_DECODER_NOT_MINE;
}

bool cog_decoder_take_pixels(cog_decoded_image *image) {
    if (image->data) return true;
    const cog_registered_image_decoder *registered = image->decoder;
    // A read still working has set no size.
    if (!registered || !registered->take_pixels || !image->data_size) {
        snprintf(image->why, sizeof image->why, "there is no image to take pixels from");
        return false;
    }
    image->data = core_api->alloc(image->data_size);
    if (registered->take_pixels(image)) return true;
    core_api->free(image->data);
    image->data = nullptr;
    return false;
}
