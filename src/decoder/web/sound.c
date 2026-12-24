// Sounds on the web (web.h; architecture.md, Decoders): opened by reading their headers alone, and read whole by the
// browser through cog.js's sound.js, a copy of the file handed to decodeAudioData, which decodes it off the main thread
// at the mix's rate, while the length and rate told stay the file's own. A stream is read on by its format's web_streams,
// opened at the first read, and again after a rewind that closed it: WebCodecs' decoder (stream.c), or cog's own, until
// the browser's takes its place (https://github.com/dvoyni/cog/issues/2047).

#include "core/api.h"
#include "decoder/web/web.h"

// The rate the browser decodes at: the mix's.
constexpr uint32_t decoded_rate = 48000;

// Starts decoding a copy of size bytes of file: the decode's number. Its size, once done, is its frames and channels.
COG_JS("decoder_sound_start") uint32_t cog_decoder_js_sound_start(const void *file, size_t size);

// Copies a decoded sound's samples, interleaved, to samples.
COG_JS("decoder_sound_read") void cog_decoder_js_sound_read(uint32_t sound, float *samples);

// ---- Whole

static cog_decoder_answer read_sound(cog_bytes file, const char *name, uint32_t *browser_sound,
                                     char why[COG_DECODER_WHY_SIZE]) {
    if (!*browser_sound) *browser_sound = cog_decoder_js_sound_start(file.ptr, file.size);
    int32_t size[2];
    return cog_decoder_web_poll(*browser_sound, name, size, why);
}

static bool copy_samples(cog_decoded_sound *sound) {
    int32_t size[2];
    cog_decoder_web_poll(sound->browser_sound, "", size, sound->why);
    if ((uint64_t)size[0] * (uint64_t)size[1] * sizeof(float) > PTRDIFF_MAX) {
        snprintf(sound->why, sizeof sound->why, "it has more frames than memory holds");
        return false;
    }
    sound->sample_rate = decoded_rate;
    sound->frame_count = (uint64_t)size[0];
    sound->channels = (uint32_t)size[1];
    sound->samples = core_api->alloc((size_t)size[0] * sound->channels * sizeof(float));
    cog_decoder_js_sound_read(sound->browser_sound, sound->samples);
    return true;
}

const cog_browser_sounds cog_decoder_web_sounds = {
    .read = read_sound, .copy_samples = copy_samples, .release = cog_decoder_web_release};

// ---- Streams

// A stream open for its header, and for its samples from the first read on.
typedef struct web_stream {
    cog_bytes file;
    cog_sound_stream samples;
} web_stream;

cog_decoder_answer cog_decoder_web_open_sound(void *payload, cog_bytes file, cog_sound_stream *stream) {
    const cog_decoder_web_sound_format *format = payload;
    if (cog_decoder_find_sound_format(file) != format->format) return COG_DECODER_NOT_MINE;
    if (!format->read_header(file, stream)) return COG_DECODER_BROKEN;
    web_stream *opened = core_api->alloc(sizeof *opened);
    *opened = (web_stream){.file = file, .samples = {.channels = stream->channels,
                                                       .sample_rate = stream->sample_rate,
                                                       .frame_count = stream->frame_count}};
    stream->state = opened;
    return COG_DECODER_DONE;
}

cog_decoder_answer cog_decoder_web_read_stream(void *payload, cog_sound_stream *stream, float *out, uint32_t frames,
                                               uint32_t *out_frames) {
    const cog_sound_decoder *decoder = ((const cog_decoder_web_sound_format *)payload)->streams;
    web_stream *opened = stream->state;
    cog_decoder_answer answer = COG_DECODER_DONE;
    if (!opened->samples.state) {
        answer = decoder->open(decoder->payload, opened->file, &opened->samples);
        // out holds the channels the header told, which a damaged file's decoder may not find.
        if (answer == COG_DECODER_DONE &&
            (opened->samples.channels != stream->channels || opened->samples.sample_rate != stream->sample_rate)) {
            snprintf(stream->why, sizeof stream->why, "the %s does not decode: its samples are not as its header tells",
                     decoder->name);
            return COG_DECODER_BROKEN;
        }
    }
    if (answer == COG_DECODER_DONE) answer = decoder->read(decoder->payload, &opened->samples, out, frames, out_frames);
    if (answer != COG_DECODER_DONE) memcpy(stream->why, opened->samples.why, sizeof stream->why);
    return answer;
}

bool cog_decoder_web_rewind_stream(void *payload, cog_sound_stream *stream) {
    const cog_sound_decoder *decoder = ((const cog_decoder_web_sound_format *)payload)->streams;
    web_stream *opened = stream->state;
    return !opened->samples.state || decoder->rewind(decoder->payload, &opened->samples);
}

void cog_decoder_web_close_stream(void *payload, cog_sound_stream *stream) {
    const cog_sound_decoder *decoder = ((const cog_decoder_web_sound_format *)payload)->streams;
    web_stream *opened = stream->state;
    if (opened && opened->samples.state) decoder->close(decoder->payload, &opened->samples);
    core_api->free(opened);
}
