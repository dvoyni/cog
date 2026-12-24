// Streams: a streamed sound's frames for one voice of it, decoded through the registered decoders from the file the
// sound keeps into a ring that the voice's render reads, by background job items or, without a device, on the rendering
// thread (architecture.md, Audio; base.h).
//
// The ring is one writer's and one reader's: the decode alone writes frames and moves written on, and the voice's
// render alone reads them and moves consumed on, each publishing its counter after the frames it covers. Both count
// frames from the stream's start, a loop's repeats unrolled, so a frame's place in the ring is its count modulo the
// ring's size. The decode never runs twice at once: the render starts a job item only once the last has finished.

#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

struct cog_audio_stream {
    uint32_t refs;  // atomic: the voice's, and a job item's while one runs
    bool filling;   // atomic: a job item decoding into it is started and not finished
    bool abandoned; // atomic: the voice let it go, so a job item started stops
    cog_audio_sound *sound; // with a reference taken: its file, read in place, and its format
    bool loop, on_render;
    // The ring: capacity frames, a power of two, of the sound's channels; NULL until the file is open.
    float *ring;
    uint64_t capacity;
    uint64_t written;  // atomic: the frames decoded into the ring so far
    uint64_t consumed; // atomic: the frames the voice has moved past, which the decode may write over
    // The decode's own.
    cog_sound_stream file;
    uint64_t pass; // frames decoded since the file's start, or the loop's last return to it
    bool silent;   // the file gives no more in this pass: silence stands for the rest of its frames
    bool failed;   // nor in any other, its failure logged and the file closed
};

// Decoded at most at once, so the frames decoded reach the voice soon after it starts.
constexpr uint64_t chunk_frames = 4096;

// About half a second at the sound's rate, as a power of two.
static uint64_t capacity_for(uint32_t sample_rate) {
    uint64_t capacity = 1024;
    while (capacity < sample_rate / 2) capacity *= 2;
    return capacity;
}

cog_audio_stream *cog_audio_stream_create(cog_audio_sound *sound, bool loop, bool on_render) {
    cog_audio_stream *stream = core_api->alloc(sizeof *stream);
    __atomic_add_fetch(&sound->refs, 1, __ATOMIC_RELAXED);
    *stream = (cog_audio_stream){
        .refs = 1,
        .sound = sound,
        .loop = loop,
        .on_render = on_render,
        .capacity = capacity_for(sound->sample_rate),
    };
    return stream;
}

static void drop(cog_audio_stream *stream) {
    if (__atomic_sub_fetch(&stream->refs, 1, __ATOMIC_ACQ_REL)) return;
    cog_decoder_close_stream(&stream->file);
    core_api->free(stream->ring);
    cog_audio_sound_drop(stream->sound);
    core_api->free(stream);
}

void cog_audio_stream_drop(cog_audio_stream *stream) {
    __atomic_store_n(&stream->abandoned, true, __ATOMIC_RELEASE);
    drop(stream);
}

// Every frame decoded, the stream not looping.
static bool done(const cog_audio_stream *stream, uint64_t written) {
    return !stream->loop && written >= stream->sound->frame_count;
}

// Gives the file up, logging why: silence stands for the rest of its frames, a loop's next rounds' too.
static void fail(cog_audio_stream *stream) {
    core_api->fail_later("sound 0x%016" PRIx64 ": %s", stream->sound->handle, stream->file.why);
    cog_decoder_close_stream(&stream->file);
    stream->failed = stream->silent = true;
}

// Opens the file and makes the ring, once: false while the decoder is still working.
static bool open_file(cog_audio_stream *stream) {
    if (stream->ring) return true;
    const cog_audio_sound *sound = stream->sound;
    // Its length is the sound's, so the decoder looks for none.
    stream->file.frame_count = sound->frame_count;
    cog_decoder_answer answer = cog_decoder_open_sound((cog_bytes){sound->file, sound->file_size}, &stream->file);
    if (answer == COG_DECODER_WORKING) return false;
    if (answer != COG_DECODER_DONE) fail(stream);
    __atomic_store_n(&stream->ring, core_api->alloc(stream->capacity * sound->channels * sizeof(float)),
                     __ATOMIC_RELEASE);
    return true;
}

// Decodes the next frames of the current pass into the ring from at, up to frames of them, at least 1: what the file
// gives, then silence once it fails, logged, or ends short of its length. How many, 0 while the decoder is still
// working.
static uint32_t decode(cog_audio_stream *stream, float *at, uint32_t frames) {
    uint32_t count = 0;
    if (!stream->silent) {
        cog_decoder_answer answer = cog_decoder_read_stream(&stream->file, at, frames, &count);
        if (answer == COG_DECODER_WORKING) return 0;
        if (answer == COG_DECODER_DONE) {
            if (count) return count;
            stream->silent = true;
        } else fail(stream);
    }
    const uint32_t channels = stream->sound->channels;
    memset(at + (size_t)count * channels, 0, (size_t)(frames - count) * channels * sizeof *at);
    return frames;
}

// Goes back to the file's start, for a loop's next round.
static void rewind_file(cog_audio_stream *stream) {
    stream->pass = 0;
    if (stream->failed) return;
    stream->silent = false;
    if (!cog_decoder_rewind_stream(&stream->file)) fail(stream);
}

// Decodes ahead until the ring is full or the stream is done; on the rendering thread only until it has written until
// frames, a chunk at a time, so it decodes as the frames are needed rather than the whole ring in one frame. The file
// is opened, and the ring made, on the first call. Returns to the file's start after its last frame when looping. False
// where the decoder is still working, to be called again.
static bool fill(cog_audio_stream *stream, uint64_t until) {
    if (!open_file(stream)) return false;
    const uint32_t channels = stream->sound->channels;
    const uint64_t count = stream->sound->frame_count;
    uint64_t written = __atomic_load_n(&stream->written, __ATOMIC_RELAXED);
    while (!done(stream, written) && !(stream->on_render && written >= until) &&
           !__atomic_load_n(&stream->abandoned, __ATOMIC_ACQUIRE)) {
        uint64_t space = stream->capacity - (written - __atomic_load_n(&stream->consumed, __ATOMIC_ACQUIRE));
        uint64_t place = written & (stream->capacity - 1);
        uint64_t frames = stream->capacity - place;
        if (frames > space) frames = space;
        if (frames > count - stream->pass) frames = count - stream->pass;
        if (frames > chunk_frames) frames = chunk_frames;
        if (!frames) break;
        uint32_t decoded = decode(stream, stream->ring + place * channels, (uint32_t)frames);
        if (!decoded) return false;
        stream->pass += decoded;
        written += decoded;
        __atomic_store_n(&stream->written, written, __ATOMIC_RELEASE);
        if (stream->pass == count && stream->loop) rewind_file(stream);
    }
    return true;
}

// A background job's item: decodes ahead, unless its voice let the stream go, called again the next frame while the
// decoder is still working, and gives up its reference.
static bool fill_item(void *payload, uint32_t) {
    cog_audio_stream *stream = payload;
    if (!__atomic_load_n(&stream->abandoned, __ATOMIC_ACQUIRE) && !fill(stream, UINT64_MAX)) return false;
    __atomic_store_n(&stream->filling, false, __ATOMIC_RELEASE);
    drop(stream);
    return true;
}

// Starts a job item decoding ahead, unless one runs: the render's, on a device. The flag is read before it is taken,
// so the frames rendered while a job runs make no atomic write.
static void fill_later(cog_audio_stream *stream) {
    if (__atomic_load_n(&stream->filling, __ATOMIC_RELAXED) ||
        __atomic_exchange_n(&stream->filling, true, __ATOMIC_ACQ_REL))
        return;
    __atomic_add_fetch(&stream->refs, 1, __ATOMIC_RELAXED);
    core_api->job_release(core_api->job_run(fill_item, stream, 1, COG_JOB_BACKGROUND));
}

bool cog_audio_stream_frames(cog_audio_stream *stream, bool last, const float **at, const float **next) {
    uint64_t consumed = __atomic_load_n(&stream->consumed, __ATOMIC_RELAXED);
    uint64_t needed = consumed + (last ? 1 : 2);
    uint64_t written = __atomic_load_n(&stream->written, __ATOMIC_ACQUIRE);
    if (stream->on_render && written < needed) {
        fill(stream, needed);
        written = __atomic_load_n(&stream->written, __ATOMIC_RELAXED);
    } else if (!stream->on_render && written < consumed + stream->capacity / 2 && !done(stream, written)) {
        fill_later(stream);
    }
    if (written < needed) return false;
    const float *ring = __atomic_load_n(&stream->ring, __ATOMIC_RELAXED);
    const uint64_t mask = stream->capacity - 1;
    const uint32_t channels = stream->sound->channels;
    *at = ring + (consumed & mask) * channels;
    *next = last ? nullptr : ring + ((consumed + 1) & mask) * channels;
    return true;
}

bool cog_audio_stream_has_begun(const cog_audio_stream *stream) {
    return __atomic_load_n(&stream->written, __ATOMIC_ACQUIRE) > 0;
}

void cog_audio_stream_advance(cog_audio_stream *stream, uint64_t frames) {
    uint64_t consumed = __atomic_load_n(&stream->consumed, __ATOMIC_RELAXED);
    __atomic_store_n(&stream->consumed, consumed + frames, __ATOMIC_RELEASE);
}
