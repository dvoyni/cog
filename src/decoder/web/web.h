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

// Asks the same, and never waits.
cog_decoder_answer cog_decoder_web_look(uint32_t decode, const char *name, int32_t size[2], char why[COG_DECODER_WHY_SIZE]);

// core's: whether the game may be suspended until the browser answers, as in cog_test_run.
COG_JS("may_items_wait") bool cog_decoder_js_may_wait(void);

// Suspends the game, through JSPI, until the decode has ended, or a stream's has got on.
COG_JS("decoder_wait") void cog_decoder_js_wait(uint32_t decode);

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
// the browser too (Streams, below), but a WAV's, by cog.

typedef struct cog_decoder_web_sound_format {
    cog_decoder_sound_format format;
    // Its header's reader, headers.c's: sets file's channels and sample_rate, and frame_count but where it is there
    // already; false where the file is broken, why set where there is more to say.
    bool (*read_header)(cog_bytes file, cog_sound_stream *stream);
    const cog_sound_decoder *streams;
} cog_decoder_web_sound_format;

// A decoder of that format, a file's static cog_registered_sound_decoder, web_name its name and web_streams what reads its
// streams, whose open is given the frame_count, channels and sample_rate its header told.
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

// ---- A WAV's stream, whose samples are read from the file, with no decoder of the browser's (wav_stream.c)

// How a WAV encodes its samples: its format's tag.
typedef enum cog_decoder_wav_encoding {
    COG_DECODER_WAV_PCM = 1,
    COG_DECODER_WAV_ADPCM = 2,
    COG_DECODER_WAV_FLOAT = 3,
    COG_DECODER_WAV_ALAW = 6,
    COG_DECODER_WAV_MULAW = 7,
    COG_DECODER_WAV_IMA_ADPCM = 0x11,
    COG_DECODER_WAV_EXTENSIBLE = 0xfffe,
} cog_decoder_wav_encoding;

// What a WAV's header tells, of each of its kinds.
typedef struct cog_decoder_web_wav {
    uint32_t encoding, channels, sample_rate;
    uint32_t block_size, bits;    // of ADPCM's block, else of a frame; and of a sample
    size_t data;                  // where its samples begin, and their size, all of it in the file
    uint64_t data_size;
    uint64_t frame_count;         // as it tells, though it may hold fewer
    bool is_big_endian;           // its samples
    bool is_unsigned;             // its samples of 8 bits
} cog_decoder_web_wav;

// Reads file's header: false where it is broken, why set where there is more to say (headers.c).
bool cog_decoder_web_read_wav(cog_bytes file, cog_decoder_web_wav *wav, char why[COG_DECODER_WHY_SIZE]);

static inline bool cog_decoder_web_is_wav_adpcm(const cog_decoder_web_wav *wav) {
    return wav->encoding == COG_DECODER_WAV_ADPCM || wav->encoding == COG_DECODER_WAV_IMA_ADPCM;
}

// The bytes of a frame of any encoding but ADPCM's.
uint32_t cog_decoder_web_get_wav_frame_size(const cog_decoder_web_wav *wav);

extern const cog_sound_decoder cog_decoder_web_wav_streams;

// ---- Streams (stream.c): a file split into packets by cog, which WebCodecs' AudioDecoder decodes, one for each stream,
// from its first read, or its first after a rewind, to its close. It is handed packets ahead of the reads, so that half a
// second waits to be read, and what it gives past the sound's length is left out, as are the frames before its start that
// the file tells of.

// Where a file's packets are read, and the bytes read: all zero before the first.
typedef struct cog_decoder_web_packets {
    size_t next;                     // where the next part of the file to read begins, an Ogg's segment
    size_t table;                    // of an Ogg's page: where its segments' sizes are,
    uint32_t segment, segment_count; // the next of them, and how many there are
    bool is_last_page;
    bool is_torn;   // set where they end before the file does, at a part that is damaged or cut short
    uint32_t skipped_frames; // what the sound's first packets decode to before its first frame
    // Of an MP3, whose packets all decode to one number of frames, packet_frames, 0 for the other formats':
    uint32_t packet_frames;
    uint32_t packet_channels; // of the packet read
    bool is_left_out; // the packet read is silence of cog's own, and what it decodes to is no part of the sound
    bool is_in_sync;  // the next frame follows the last
    size_t reservoir; // the bytes of the frames before, which a frame's bits may begin in
    uint8_t *bytes; // from core_api->alloc
    size_t size, capacity;
} cog_decoder_web_packets;

// Adds size bytes to those read.
void cog_decoder_web_add_bytes(cog_decoder_web_packets *packets, const void *bytes, size_t size);

// A format WebCodecs decodes: its stream's decoder's payload.
typedef struct cog_decoder_web_codec {
    const char *name;  // "Ogg Vorbis"
    const char *codec; // WebCodecs' own, "vorbis"
    // Reads the packets before the sound's, sets skipped_frames and packet_frames, and leaves in bytes the description an
    // AudioDecoder of the codec asks for, none where it asks for none: false where the file is broken.
    bool (*describe)(cog_bytes file, cog_decoder_web_packets *packets);
    // Adds the next packet to bytes: false where there is no more.
    bool (*read_packet)(cog_bytes file, cog_decoder_web_packets *packets);
} cog_decoder_web_codec;

// COG_DECODER_WEB_SOUND's web_streams of the format codec, a cog_decoder_web_codec.
#define COG_DECODER_WEB_STREAMS(codec)                                                                                 \
    {                                                                                                                  \
        .payload = &(codec), .open = cog_decoder_web_open_packets, .read = cog_decoder_web_read_packets,               \
        .rewind = cog_decoder_web_rewind_packets, .close = cog_decoder_web_close_packets                               \
    }

cog_decoder_answer cog_decoder_web_open_packets(void *payload, cog_bytes file, cog_sound_stream *stream);
cog_decoder_answer cog_decoder_web_read_packets(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                                uint32_t *out_frames);
bool cog_decoder_web_rewind_packets(void *payload, cog_sound_stream *stream);
void cog_decoder_web_close_packets(void *payload, cog_sound_stream *stream);

// An Ogg's read_packet (headers.c), Vorbis's and Opus's, whose packets may go on from one page to the next. A page that
// is damaged or cut short ends them, as it does natively.
bool cog_decoder_web_read_ogg_packet(cog_bytes file, cog_decoder_web_packets *packets);

// An MP3's describe and read_packet (headers.c), whose packets are its frames but the one that holds its tag. Where the
// native decoder starts anew, at the first and past bytes that are no frame's, a packet of silence comes first, so that
// what a browser drops of its first packet is no sound; and a frame whose bits begin in one that is not there, which the
// native decoder leaves out, is made silence too, since the next one's bits may begin in it.
bool cog_decoder_web_describe_mp3(cog_bytes file, cog_decoder_web_packets *packets);
bool cog_decoder_web_read_mp3_packet(cog_bytes file, cog_decoder_web_packets *packets);

#endif // COG_DECODER_WEB_H
