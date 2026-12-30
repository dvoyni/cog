// cog/decoder.h: the decoders: each reads one format of image or sound, registered by a game, cog's or its own, and read
// through by the game itself. Plain exports, no api. Transcribed from docs/api.md, decoder; a change here changes
// api.md in the same commit.

#ifndef COG_PUBLIC_DECODER_H
#define COG_PUBLIC_DECODER_H

#include "core.h"
#include "plugins/gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cog_decoder_answer {
    COG_DECODER_NOT_MINE,   // the bytes are another format's: the next decoder is asked
    COG_DECODER_BROKEN,     // its format, but it cannot be read: why holds the reason
    COG_DECODER_WORKING,    // not yet: the same call is made again later, with the same arguments
    COG_DECODER_DONE
} cog_decoder_answer;

#define COG_DECODER_WHY_SIZE 256

// What a read of an image gives. All zero before the first call. One thread's at a time.
typedef struct cog_decoded_image {
    cog_size       size;            // the top mip's
    cog_gfx_format format;          // RGBA8, straight alpha, rows from the top; or a compressed one, never an sRGB form
    uint32_t       mip_count;       // 1 for RGBA8; what the file holds for a compressed one
    uint8_t       *data;            // the mips one after another, the largest first, tightly packed, from core_api->alloc;
                                    // NULL while the browser keeps the image
    size_t         data_size;
    uint32_t       browser_image;   // on the web, cog.js's number of the image the browser keeps; else 0. cog's alone sets it
    void          *state;           // the decoder's own, from its first call to its release
    const void    *decoder;         // cog's: which decoder reads it
    char           why[COG_DECODER_WHY_SIZE];   // a phrase, for any answer but WORKING and DONE
} cog_decoded_image;

// A decoder of images, a game's own. Its functions are called from any thread, for several files at once.
typedef struct cog_image_decoder {
    const char *name;               // the format's, "AVIF"
    void       *payload;
    // Looks at the file's first bytes, never empty, and answers. NOT_MINE leaves image as it was, and after WORKING is
    // BROKEN. BROKEN writes why; one left empty reads "the AVIF does not decode". WORKING keeps what it needs in state,
    // and sets nothing else. DONE fills size to data_size.
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_bytes file, cog_decoded_image *image);
    // Lets state go, once, after any answer but NOT_MINE; cog frees data. NULL where it keeps none.
    COG_THREADSAFE void (*release)(void *payload, cog_decoded_image *image);
} cog_image_decoder;

// What a read of a whole sound gives. All zero before the first call. One thread's at a time.
typedef struct cog_decoded_sound {
    uint32_t channels;              // 1 or 2
    uint32_t sample_rate;           // the file's
    uint64_t frame_count;           // exact, at sample_rate
    float   *samples;               // frame_count of channels, interleaved, from core_api->alloc; NULL while the browser
                                    // keeps the sound
    uint32_t browser_sound;         // on the web, cog.js's number of the sound the browser keeps; else 0. cog's alone sets it
    void    *state;                 // cog's, while it reads or the browser keeps the sound
    char     why[COG_DECODER_WHY_SIZE];     // a phrase, for any answer but WORKING and DONE
} cog_decoded_sound;

// A sound open to be read on. All zero before the first call, but for a frame_count already known, which is taken as it
// is, so that a second stream of a file does not look for its length again. One thread's at a time.
typedef struct cog_sound_stream {
    uint32_t    channels;           // 1 or 2
    uint32_t    sample_rate;        // the file's
    uint64_t    frame_count;        // exact, at sample_rate, though a damaged file may give fewer, or more
    void       *state;              // the decoder's own, from its open to its close
    const void *decoder;            // cog's: which decoder reads it
    char        why[COG_DECODER_WHY_SIZE];  // a phrase, for any answer but WORKING and DONE, and for a rewind that fails
} cog_sound_stream;

// A decoder of sounds, a game's own, which reads a whole sound through the same four. Its functions are called from any
// thread, for several files at once, but one stream's one at a time.
typedef struct cog_sound_decoder {
    const char *name;               // the format's, "FLAC"
    void       *payload;
    // Looks at the file's first bytes, never empty, and answers. The file stays where it is until close. NOT_MINE leaves
    // stream as it was, and after WORKING is BROKEN. BROKEN writes why; one left empty reads "the FLAC does not decode".
    // WORKING keeps what it needs in state, and sets nothing else. DONE fills channels, the file's own, however many,
    // since cog refuses more than 2, sample_rate, and frame_count, but one there already is kept.
    COG_THREADSAFE cog_decoder_answer (*open)(void *payload, cog_bytes file, cog_sound_stream *stream);
    // Writes the next frames to out, which holds frames of them, at least 1, interleaved, and to out_frames, 0 before the
    // call, how many. DONE gives 1 or more, or 0 at the end; WORKING none yet; and BROKEN, with why, those before the
    // fault. NOT_MINE is taken as BROKEN.
    COG_THREADSAFE cog_decoder_answer (*read)(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                              uint32_t *out_frames);
    // Goes back to the first frame, at once: the reads after it may be WORKING. False, with why, where it cannot.
    COG_THREADSAFE bool (*rewind)(void *payload, cog_sound_stream *stream);
    // Lets state go, once, after any answer of open's but NOT_MINE. NULL where it keeps none.
    COG_THREADSAFE void (*close)(void *payload, cog_sound_stream *stream);
} cog_sound_decoder;

// Registering: called only on main()'s thread, before cog_run or cog_test_run, before or after the plugins.

// Registers every decoder of cog's, each as its own call below does. cog_plugin_register_builtins registers none.
COG_API void cog_decoder_register_builtins(void);

// Registers one of cog's alone, and a static or web game links no other. On the web an image's is the browser's, but for
// KTX2's, which decodes nothing: it gives the file's blocks, BC1, BC4, BC5, BC7 or ASTC 4x4, 6x6 or 8x8, with the mips
// it holds, and never whether the file says sRGB. Its KTX2 is one 2D image of whole blocks, with no zstd or zlib inside.
// A sound's reads a whole one by the browser there, and a stream too, which needs a secure context, but for a WAV's,
// which cog reads from the file. Registering one again does nothing.
COG_API void cog_decoder_register_png(void);
COG_API void cog_decoder_register_jpeg(void);
COG_API void cog_decoder_register_webp(void);
COG_API void cog_decoder_register_ktx2(void);
COG_API void cog_decoder_register_opus(void);     // Ogg Opus, preferred; not in WebM or MP4
COG_API void cog_decoder_register_vorbis(void);   // Ogg Vorbis
COG_API void cog_decoder_register_mp3(void);      // on the web not one of Layer I or II, nor of a free format's bitrate
COG_API void cog_decoder_register_wav(void);      // and RIFX, RF64, Wave64 and AIFF

// Registers the game's own, asked in the order registered, before any of cog's. The struct is copied; its name and what
// its payload points to are not, and stay valid until the process ends, since a background job may still be reading as
// cog_run returns. One with no name or no read does nothing and sets the last error.
COG_API void cog_decoder_register_image(const cog_image_decoder *decoder);

// Registers the game's own decoder of sounds, as cog_decoder_register_image does one of images. One with no name, open,
// read or rewind does nothing and sets the last error.
COG_API void cog_decoder_register_sound(const cog_sound_decoder *decoder);

// Reads a whole image through the first decoder that takes it. file stays valid until the answer is not WORKING, which
// on the web it is until the browser has answered, but under cog_test_run, which waits for it in place.
// NOT_MINE: no registered decoder takes it, why naming the call to add where cog knows the format.
// After WORKING and DONE the caller releases image; after NOT_MINE and BROKEN it holds nothing but why. The answer and
// why are the caller's: nothing is logged, and no last error is set. A JPEG's EXIF orientation is applied on the web, by
// the browser, and not natively, so art is saved without one. An animated WebP is BROKEN natively, and on the web may
// read as its first frame.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_image(cog_bytes file, cog_decoded_image *image);

// Has a DONE image's data in the game's memory: at once true where it is there, as it always is natively; on the web
// copied from the browser, which lets its image go, alpha exact and the colours of nearly transparent pixels rounded.
// False, with why, where the browser does not give it, or image holds none.
COG_API COG_THREADSAFE bool cog_decoder_take_pixels(cog_decoded_image *image);

// Lets go of what a read gave, once, or gives up one still WORKING, and zeroes image. data goes with it: to keep it, set
// the field NULL first, and free it with core_api->free. An image all zero is left so.
COG_API COG_THREADSAFE void cog_decoder_release_image(cog_decoded_image *image);

// Reads an 8-bit PNG, RGB or RGBA, to its exact bytes on every system, for numbers kept in a picture, such as a splat
// map's weights: a browser's decoder, and so cog_decoder_read_image on the web, may have multiplied its first three
// channels by the fourth. Needs no decoder registered. RGBA8, one mip, its data in the game's memory; a fourth channel
// the file lacks reads 0. The answers, and what is valid until when and released, are cog_decoder_read_image's: on the
// web it is WORKING until the browser has unpacked the file. NOT_MINE for what is no PNG. BROKEN, with why, for a
// palette, a grey, a 16-bit or an interlaced one, and for one that is damaged.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_exact_png(cog_bytes file, cog_decoded_image *image);

// Reads a whole sound through the first decoder that takes it, as cog_decoder_read_image reads an image: the same
// answers, and what the caller releases after each. A file that ends short of the length it told has the frame_count
// that came. BROKEN too: a sound of more than 2 channels, whichever decoder read it, since cog mixes none down, or of
// a sample rate of 0, neither of which the browser is handed on the web. There frame_count and sample_rate are the file's
// own, read from its header, until the samples are taken; the browser may give others of a damaged file.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_sound(cog_bytes file, cog_decoded_sound *sound);

// Has a DONE sound's samples in the game's memory: at once true where they are there, as they always are natively; on the
// web copied from the browser, which lets its sound go. The browser's are at 48 kHz, and sample_rate and frame_count
// become theirs. False, with why, where memory does not hold them, or sound holds none.
COG_API COG_THREADSAFE bool cog_decoder_take_samples(cog_decoded_sound *sound);

// Lets go of what a read gave, once, or gives up one still WORKING, and zeroes sound. samples go with it: to keep them,
// set the field NULL first, and free them with core_api->free. A sound all zero is left so.
COG_API COG_THREADSAFE void cog_decoder_release_sound(cog_decoded_sound *sound);

// Opens a sound to be read on in pieces, through the first decoder that takes it. The answers are a read's, but file
// stays valid until the stream is closed. After WORKING and DONE the caller closes stream; after NOT_MINE and BROKEN,
// which a sound of more than 2 channels or of a sample rate of 0 is, there is nothing to close.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_open_sound(cog_bytes file, cog_sound_stream *stream);

// Reads the next frames of an open stream into out, which holds frames of them, at least 1, times its channels: how many
// in out_frames. DONE gives 1 or more, fewer than asked being no end, and 0 at the end; WORKING gives 0, and is called
// again later. BROKEN, with why, gives those before the fault, and the stream is then only closed. Nothing stops it at
// frame_count: the caller does, as a whole read and audio do.
COG_API COG_THREADSAFE cog_decoder_answer cog_decoder_read_stream(cog_sound_stream *stream, float *out, uint32_t frames,
                                                                  uint32_t *out_frames);

// Goes back to an open stream's first frame, so that the reads after it give the same frames again, though they may be
// WORKING first. False, with why, where the decoder cannot.
COG_API COG_THREADSAFE bool cog_decoder_rewind_stream(cog_sound_stream *stream);

// Closes a stream, open or still WORKING, once, and zeroes it. One all zero is left so.
COG_API COG_THREADSAFE void cog_decoder_close_stream(cog_sound_stream *stream);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_DECODER_H
