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

#include <inttypes.h>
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

static bool is_ktx2(cog_bytes file) {
    return starts_with(file, (const uint8_t[]){0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, '\r', '\n', 0x1a, '\n'}, 12);
}

// RIFF, 4 bytes of size, and WEBP: a WAV starts with RIFF too.
static bool is_webp(cog_bytes file) {
    return cog_decoder_holds_at(file, 0, "RIFF") && cog_decoder_holds_at(file, 8, "WEBP");
}

static bool is_opus(cog_bytes file) {
    return cog_decoder_holds_at(file, 0, "OggS") && cog_decoder_holds_at(file, 28, "OpusHead");
}

static bool is_vorbis(cog_bytes file) {
    return cog_decoder_holds_at(file, 0, "OggS") && cog_decoder_holds_at(file, 28, "\x01vorbis");
}

// An ID3 tag, or a frame's header: 11 bits set, then 2 of the version and 2 of the layer, which is never 0.
static bool is_mp3(cog_bytes file) {
    const uint8_t *bytes = file.ptr;
    return cog_decoder_holds_at(file, 0, "ID3") ||
           (file.size >= 2 && bytes[0] == 0xff && (bytes[1] & 0xe0) == 0xe0 && (bytes[1] & 0x06) != 0);
}

// WAV, and what else miniaudio's decoder of it reads: its big-endian and its 64-bit forms, Wave64 by its GUID, and AIFF.
static bool is_wav(cog_bytes file) {
    if (cog_decoder_holds_at(file, 8, "WAVE"))
        return cog_decoder_holds_at(file, 0, "RIFF") || cog_decoder_holds_at(file, 0, "RIFX") ||
               cog_decoder_holds_at(file, 0, "RF64");
    if (cog_decoder_holds_at(file, 0, "FORM"))
        return cog_decoder_holds_at(file, 8, "AIFF") || cog_decoder_holds_at(file, 8, "AIFC");
    static const uint8_t wave64[] = {'r',  'i',  'f',  'f',  0x2e, 0x91, 0xcf, 0x11,
                                     0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00};
    return starts_with(file, wave64, sizeof wave64);
}

// What else sounds come in, Opus and AAC among them: a WebM, by its EBML header, and an MP4.
static bool is_container(cog_bytes file) {
    return starts_with(file, (const uint8_t[]){0x1a, 0x45, 0xdf, 0xa3}, 4) || cog_decoder_holds_at(file, 4, "ftyp");
}

// A format told by its first bytes, and what names it where no registered decoder takes it.
typedef struct known_format {
    bool (*matches)(cog_bytes file);
    const char *name; // with its article
    const char *advice; // what to do about it
} known_format;

static const known_format image_formats[] = {
    [COG_DECODER_IMAGE_PNG] = {is_png, "a PNG", "call cog_decoder_register_png"},
    [COG_DECODER_IMAGE_JPEG] = {is_jpeg, "a JPEG", "call cog_decoder_register_jpeg"},
    [COG_DECODER_IMAGE_WEBP] = {is_webp, "a WebP", "call cog_decoder_register_webp"},
    [COG_DECODER_IMAGE_KTX2] = {is_ktx2, "a KTX2", "call cog_decoder_register_ktx2"},
};

cog_decoder_image_format cog_decoder_find_image_format(cog_bytes file) {
    for (size_t i = COG_DECODER_IMAGE_UNKNOWN + 1; i < sizeof image_formats / sizeof *image_formats; i++)
        if (image_formats[i].matches(file)) return (cog_decoder_image_format)i;
    return COG_DECODER_IMAGE_UNKNOWN;
}

static const known_format sound_formats[] = {
    [COG_DECODER_SOUND_OPUS] = {is_opus, "an Ogg Opus", "call cog_decoder_register_opus"},
    [COG_DECODER_SOUND_VORBIS] = {is_vorbis, "an Ogg Vorbis", "call cog_decoder_register_vorbis"},
    [COG_DECODER_SOUND_MP3] = {is_mp3, "an MP3", "call cog_decoder_register_mp3"},
    [COG_DECODER_SOUND_WAV] = {is_wav, "a WAV", "call cog_decoder_register_wav"},
    [COG_DECODER_SOUND_CONTAINER] = {is_container, "a WebM or an MP4", "cog's take Opus in an Ogg file"},
};

cog_decoder_sound_format cog_decoder_find_sound_format(cog_bytes file) {
    for (size_t i = COG_DECODER_SOUND_UNKNOWN + 1; i < sizeof sound_formats / sizeof *sound_formats; i++)
        if (sound_formats[i].matches(file)) return (cog_decoder_sound_format)i;
    return COG_DECODER_SOUND_UNKNOWN;
}

// ---- Registering

// The decoders of images in the order they are asked: the game's own, then cog's, which start at *first_builtin.
static cog_registered_image_decoder *first_image_decoder;
static cog_registered_image_decoder **first_builtin = &first_image_decoder;

static void *allocate_registered(size_t size, const char *call) {
    void *registered = malloc(size);
    if (registered) return registered;
    core_log(COG_LOG_FATAL, "%s: out of memory: %zu bytes", call, size);
    abort(); // core_log has aborted already; this tells the compiler so
}

void cog_decoder_register_image(const cog_image_decoder *decoder) {
    if (!decoder || !decoder->name || !decoder->read) {
        core_fail_at_call(__func__, "%s is NULL", !decoder ? "decoder" : !decoder->name ? "decoder->name" : "decoder->read");
        return;
    }
    cog_registered_image_decoder *own = allocate_registered(sizeof *own, __func__);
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

// Those of sounds, likewise.
static cog_registered_sound_decoder *first_sound_decoder;
static cog_registered_sound_decoder **first_builtin_sound = &first_sound_decoder;

void cog_decoder_register_sound(const cog_sound_decoder *decoder) {
    const char *missing = !decoder           ? "decoder"
                          : !decoder->name   ? "decoder->name"
                          : !decoder->open   ? "decoder->open"
                          : !decoder->read   ? "decoder->read"
                          : !decoder->rewind ? "decoder->rewind"
                                             : nullptr;
    if (missing) {
        core_fail_at_call(__func__, "%s is NULL", missing);
        return;
    }
    cog_registered_sound_decoder *own = allocate_registered(sizeof *own, __func__);
    *own = (cog_registered_sound_decoder){.decoder = *decoder, .next = *first_builtin_sound};
    *first_builtin_sound = own;
    first_builtin_sound = &own->next;
}

void cog_decoder_register_builtin_sound(cog_registered_sound_decoder *decoder) {
    cog_registered_sound_decoder **end = first_builtin_sound;
    for (; *end; end = &(*end)->next)
        if (*end == decoder) return;
    *end = decoder;
}

// ---- What a read that fails says

static cog_decoder_answer refuse_empty(char why[COG_DECODER_WHY_SIZE]) {
    snprintf(why, COG_DECODER_WHY_SIZE, "the file is empty");
    return COG_DECODER_NOT_MINE;
}

// No registered decoder takes a file of format, the unknown one's having no name.
static cog_decoder_answer refuse_format(const known_format *format, char why[COG_DECODER_WHY_SIZE]) {
    if (format->name)
        snprintf(why, COG_DECODER_WHY_SIZE, "no registered decoder takes %s: %s", format->name, format->advice);
    else snprintf(why, COG_DECODER_WHY_SIZE, "no registered decoder takes the file");
    return COG_DECODER_NOT_MINE;
}

// The reason of a decoder that gave none.
static void explain_broken(const char *name, char why[COG_DECODER_WHY_SIZE]) {
    if (!why[0]) snprintf(why, COG_DECODER_WHY_SIZE, "the %s does not decode", name);
}

// ---- Reading images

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
    explain_broken(registered->decoder.name, image->why);
    memcpy(why, image->why, sizeof why);
    cog_decoder_release_image(image);
    memcpy(image->why, why, sizeof why);
    return COG_DECODER_BROKEN;
}

cog_decoder_answer cog_decoder_read_image_by(const cog_registered_image_decoder *registered, cog_bytes file,
                                             cog_decoded_image *image) {
    // What it worked on is its own, so it cannot disown it now.
    const bool is_working = image->decoder != nullptr;
    image->decoder = registered;
    image->why[0] = '\0'; // what a failed cog_decoder_take_pixels left is not the decoder's reason
    cog_decoder_answer answer = registered->decoder.read(registered->decoder.payload, file, image);
    if (answer == COG_DECODER_BROKEN || (is_working && answer == COG_DECODER_NOT_MINE)) return end_broken(registered, image);
    if (answer == COG_DECODER_NOT_MINE) image->decoder = nullptr;
    return answer;
}

cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image) {
    if (!file.ptr || !file.size) return refuse_empty(image->why);
    // One still working is asked again, and no other.
    const cog_registered_image_decoder *registered = image->decoder ? image->decoder : first_image_decoder;
    for (; registered; registered = registered->next) {
        cog_decoder_answer answer = cog_decoder_read_image_by(registered, file, image);
        if (answer != COG_DECODER_NOT_MINE) return answer;
    }
    return refuse_format(&image_formats[cog_decoder_find_image_format(file)], image->why);
}

bool cog_decoder_read_image_header(cog_bytes file, cog_decoder_image_header *header) {
    *header = (cog_decoder_image_header){.format = COG_GFX_FORMAT_RGBA8, .mip_count = 1};
    const cog_registered_image_decoder *registered = *first_builtin;
    while (registered && !registered->read_header(file, header)) registered = registered->next;
    if (registered && !header->bytes) {
        const uint64_t pixels = (uint64_t)(uint32_t)header->size.w * (uint32_t)header->size.h;
        // So that a damaged file's never overflow a sum.
        header->bytes = (pixels < UINT32_MAX ? pixels : UINT32_MAX) * 4;
    }
    return registered;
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

// ---- Reading sounds on

void cog_decoder_close_stream(cog_sound_stream *stream) {
    const cog_registered_sound_decoder *registered = stream->decoder;
    if (registered && registered->decoder.close) registered->decoder.close(registered->decoder.payload, stream);
    *stream = (cog_sound_stream){};
}

// Closes a stream its open found broken, which leaves nothing but why.
static cog_decoder_answer close_broken(const cog_registered_sound_decoder *registered, cog_sound_stream *stream) {
    char why[COG_DECODER_WHY_SIZE];
    explain_broken(registered->decoder.name, stream->why);
    memcpy(why, stream->why, sizeof why);
    cog_decoder_close_stream(stream);
    memcpy(stream->why, why, sizeof why);
    return COG_DECODER_BROKEN;
}

cog_decoder_answer cog_decoder_open_sound(cog_bytes file, cog_sound_stream *stream) {
    if (!file.ptr || !file.size) return refuse_empty(stream->why);
    // One still working is asked again, and no other, as an image's is.
    const bool is_working = stream->decoder != nullptr;
    const cog_registered_sound_decoder *registered = is_working ? stream->decoder : first_sound_decoder;
    for (; registered; registered = registered->next) {
        stream->decoder = registered;
        stream->why[0] = '\0';
        cog_decoder_answer answer = registered->decoder.open(registered->decoder.payload, file, stream);
        if (answer == COG_DECODER_BROKEN || (is_working && answer == COG_DECODER_NOT_MINE))
            return close_broken(registered, stream);
        if (answer == COG_DECODER_NOT_MINE) continue;
        if (answer == COG_DECODER_DONE && (stream->channels < 1 || stream->channels > 2)) {
            snprintf(stream->why, sizeof stream->why, "it has %" PRIu32 " channels: a sound has 1 or 2", stream->channels);
            return close_broken(registered, stream);
        }
        if (answer == COG_DECODER_DONE && !stream->sample_rate) {
            snprintf(stream->why, sizeof stream->why, "it has a sample rate of 0");
            return close_broken(registered, stream);
        }
        return answer;
    }
    stream->decoder = nullptr;
    return refuse_format(&sound_formats[cog_decoder_find_sound_format(file)], stream->why);
}

cog_decoder_answer cog_decoder_read_stream(cog_sound_stream *stream, float *out, uint32_t frames, uint32_t *out_frames) {
    *out_frames = 0;
    const cog_registered_sound_decoder *registered = stream->decoder;
    if (!registered) {
        snprintf(stream->why, sizeof stream->why, "the stream is not open");
        return COG_DECODER_BROKEN;
    }
    stream->why[0] = '\0';
    cog_decoder_answer answer = registered->decoder.read(registered->decoder.payload, stream, out, frames, out_frames);
    if (answer == COG_DECODER_DONE || answer == COG_DECODER_WORKING) return answer;
    explain_broken(registered->decoder.name, stream->why);
    return COG_DECODER_BROKEN;
}

bool cog_decoder_rewind_stream(cog_sound_stream *stream) {
    const cog_registered_sound_decoder *registered = stream->decoder;
    if (!registered) {
        snprintf(stream->why, sizeof stream->why, "the stream is not open");
        return false;
    }
    stream->why[0] = '\0';
    if (registered->decoder.rewind(registered->decoder.payload, stream)) return true;
    if (!stream->why[0])
        snprintf(stream->why, sizeof stream->why, "the %s does not go back to its start", registered->decoder.name);
    return false;
}

// ---- Reading whole sounds: a stream read to its end, or opened for its header and the rest left to the browser

// A whole read's state while it works, and until its release while the browser keeps the sound.
typedef struct whole_read {
    cog_sound_stream stream;
    bool is_open;
    float *samples;       // room for capacity frames, NULL until any are read
    uint64_t capacity;
    uint64_t frame_count; // those read so far
} whole_read;

static void free_whole_read(whole_read *whole) {
    cog_decoder_close_stream(&whole->stream);
    core_api->free(whole->samples);
    core_api->free(whole);
}

// The room a whole read starts with, in frames: over 20 seconds, so few sounds grow it.
constexpr uint64_t first_capacity = 1 << 20;

// Makes room for more frames, twice as many each time, and never more than the stream told. The length is not trusted
// with memory at once, since a damaged file may tell any. False, with why, where no memory holds them.
static bool grow_samples(whole_read *whole) {
    const size_t frame_size = whole->stream.channels * sizeof(float);
    uint64_t capacity = whole->capacity ? whole->capacity * 2 : first_capacity;
    if (capacity > whole->stream.frame_count) capacity = whole->stream.frame_count;
    // At least one, so that a sound of none has samples too.
    if (!capacity) capacity = 1;
    if (capacity > PTRDIFF_MAX / frame_size) {
        snprintf(whole->stream.why, sizeof whole->stream.why, "it has more frames than memory holds");
        return false;
    }
    whole->samples = core_api->realloc(whole->samples, (size_t)capacity * frame_size);
    whole->capacity = capacity;
    return true;
}

// What reads whole's sound, open, in the stream's place, or NULL. One of no frames has nothing to decode.
static const cog_browser_sounds *get_browser(const whole_read *whole) {
    const cog_registered_sound_decoder *registered = whole->stream.decoder;
    return whole->stream.frame_count ? registered->browser : nullptr;
}

// Opens the stream, or reads it on, until it is done or the decoder is still working, or has the browser read the file,
// its number of the sound in browser_sound.
static cog_decoder_answer continue_whole_read(cog_bytes file, whole_read *whole, uint32_t *browser_sound) {
    cog_sound_stream *stream = &whole->stream;
    if (!whole->is_open) {
        cog_decoder_answer answer = cog_decoder_open_sound(file, stream);
        if (answer != COG_DECODER_DONE) return answer;
        whole->is_open = true;
    }
    const cog_browser_sounds *browser = get_browser(whole);
    if (browser) {
        const cog_registered_sound_decoder *registered = stream->decoder;
        return browser->read(file, registered->decoder.name, browser_sound, stream->why);
    }
    if (!whole->samples && !grow_samples(whole)) return COG_DECODER_BROKEN;
    while (whole->frame_count < stream->frame_count) {
        if (whole->frame_count == whole->capacity && !grow_samples(whole)) return COG_DECODER_BROKEN;
        const uint64_t left = whole->capacity - whole->frame_count;
        uint32_t count;
        cog_decoder_answer answer =
            cog_decoder_read_stream(stream, whole->samples + whole->frame_count * stream->channels,
                                    left < UINT32_MAX ? (uint32_t)left : UINT32_MAX, &count);
        if (answer != COG_DECODER_DONE) return answer;
        if (!count) break;
        whole->frame_count += count;
    }
    return COG_DECODER_DONE;
}

cog_decoder_answer cog_decoder_read_sound(cog_bytes file, cog_decoded_sound *sound) {
    whole_read *whole = sound->state;
    if (!whole) {
        whole = core_api->alloc(sizeof *whole);
        *whole = (whole_read){};
    }
    uint32_t browser_sound = sound->browser_sound;
    cog_decoder_answer answer = continue_whole_read(file, whole, &browser_sound);
    *sound = (cog_decoded_sound){.state = whole, .browser_sound = browser_sound};
    if (answer == COG_DECODER_WORKING) return answer;
    if (answer == COG_DECODER_DONE) {
        sound->channels = whole->stream.channels;
        sound->sample_rate = whole->stream.sample_rate;
        // The browser may add to a sound's ends or drop from them, so its length stays the file's.
        sound->frame_count = browser_sound ? whole->stream.frame_count : whole->frame_count;
        if (browser_sound) return answer;
        sound->samples = whole->samples;
        whole->samples = nullptr;
        free_whole_read(whole);
        sound->state = nullptr;
        return answer;
    }
    char why[COG_DECODER_WHY_SIZE];
    memcpy(why, whole->stream.why, sizeof why);
    cog_decoder_release_sound(sound);
    memcpy(sound->why, why, sizeof why);
    return answer;
}

// Lets go of what the browser keeps of sound, decoded or not yet, and of the read's state.
static void release_read(cog_decoded_sound *sound) {
    whole_read *whole = sound->state;
    if (!whole) return;
    if (sound->browser_sound) get_browser(whole)->release(sound->browser_sound);
    free_whole_read(whole);
    sound->browser_sound = 0;
    sound->state = nullptr;
}

bool cog_decoder_take_samples(cog_decoded_sound *sound) {
    if (sound->samples) return true;
    // A read still working has set no length.
    if (!sound->browser_sound || !sound->frame_count) {
        snprintf(sound->why, sizeof sound->why, "there is no sound to take samples from");
        return false;
    }
    if (!get_browser(sound->state)->copy_samples(sound)) return false;
    release_read(sound);
    return true;
}

void cog_decoder_release_sound(cog_decoded_sound *sound) {
    release_read(sound);
    core_api->free(sound->samples);
    *sound = (cog_decoded_sound){};
}
