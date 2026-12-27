// Sounds created from any thread into their handles, decoded by the registered decoders, or their format read when
// streamed, in a background job item, their states, durations, gets and destroys (api.md, audio and Resources;
// architecture.md, Audio, Resources and Errors; base.h).
//
// A sound starts with two references, its handle's and its read's; each voice of it the mix holds takes another.
// Taking one by its handle and the handle's destroy giving up its own go under one lock, so a sound looked up is never
// freed before its reference is taken.

#include "audio/api.h"
#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"
#include "core/traits.h"

#include <string.h>

static cog_mutex lock;

void cog_audio_sound_drop(cog_audio_sound *sound) {
    if (__atomic_sub_fetch(&sound->refs, 1, __ATOMIC_ACQ_REL)) return;
    if (cog_audio_hooks.free_buffer) cog_audio_hooks.free_buffer(sound);
    core_api->free(sound->file);
    core_api->free(sound->frames);
    core_api->free(sound);
}

// The handle lets its sound go: unloaded, failed, destroyed, or its create refused or dropped.
static void release(void *object) {
    cog_audio_sound *sound = object;
    core_api->mutex_lock(&lock);
    __atomic_store_n(&sound->released, true, __ATOMIC_RELEASE);
    cog_audio_sound_drop(sound);
    core_api->mutex_unlock(&lock);
}

static const cog_resource_type sound_resource = {.name = "sound", .destroy = release};

cog_audio_sound *cog_audio_sound_take(uint64_t handle, const char *call, cog_resource_state *state) {
    char why[COG_RESOURCE_WHY_SIZE];
    core_api->mutex_lock(&lock);
    cog_audio_sound *sound = core_api->resource_object_why(handle, &sound_resource, call, state, why);
    if (sound && *state != COG_RESOURCE_FAILED) __atomic_add_fetch(&sound->refs, 1, __ATOMIC_RELAXED);
    core_api->mutex_unlock(&lock);
    if (*state != COG_RESOURCE_FAILED) return sound;
    if (call && *why) core_api->fail_at_call(call, "%s", why);
    return nullptr;
}

bool cog_audio_sound_is_gone(uint64_t handle) {
    cog_resource_state state;
    core_api->resource_object(handle, &sound_resource, nullptr, &state, nullptr);
    return state == COG_RESOURCE_FAILED;
}

// A sound's read, its background job's, from its create to its answer.
typedef struct sound_read {
    cog_audio_sound *sound;
    bool is_by_length;         // its length says whether it is streamed, once open_file has it
    cog_sound_stream stream;   // a streamed one's file, open for its format
    cog_decoded_sound decoded; // a decoded one's samples
} sound_read;

// Reads the whole of a decoded sound, and hands its samples to sound, or to the implementation.
static cog_decoder_answer read_whole(sound_read *read, char why[COG_DECODER_WHY_SIZE]) {
    cog_audio_sound *sound = read->sound;
    cog_decoded_sound *decoded = &read->decoded;
    cog_decoder_answer answer = cog_decoder_read_sound((cog_bytes){sound->file, sound->file_size}, decoded);
    if (answer == COG_DECODER_DONE) {
        sound->channels = decoded->channels;
        sound->sample_rate = decoded->sample_rate;
        sound->frame_count = decoded->frame_count;
        if (cog_audio_hooks.take_samples) cog_audio_hooks.take_samples(sound, decoded);
        else {
            sound->frames = decoded->samples;
            decoded->samples = nullptr;
        }
    } else if (answer != COG_DECODER_WORKING) memcpy(why, decoded->why, sizeof decoded->why);
    return answer;
}

// Opens a streamed sound's file for its format, and leaves it to the implementation, or to its voices' streams; one
// streamed by its length that is no longer than COG_SOUND_STREAM_SECONDS is read whole instead.
static cog_decoder_answer open_file(sound_read *read, char why[COG_DECODER_WHY_SIZE]) {
    cog_audio_sound *sound = read->sound;
    cog_sound_stream *stream = &read->stream;
    cog_decoder_answer answer = cog_decoder_open_sound((cog_bytes){sound->file, sound->file_size}, stream);
    if (answer == COG_DECODER_WORKING) return answer;
    if (answer != COG_DECODER_DONE) {
        memcpy(why, stream->why, sizeof stream->why);
        return answer;
    }
    sound->streamed = !read->is_by_length ||
                      (double)stream->frame_count > (double)COG_SOUND_STREAM_SECONDS * stream->sample_rate;
    if (sound->streamed) {
        sound->channels = stream->channels;
        sound->sample_rate = stream->sample_rate;
        sound->frame_count = stream->frame_count;
    }
    cog_decoder_close_stream(stream);
    if (!sound->streamed) return read_whole(read, why);
    if (cog_audio_hooks.take_file) cog_audio_hooks.take_file(sound);
    return answer;
}

// A background job's item: reads the sound, unless its handle let it go first, and gives up the read's reference,
// called again the next frame while it is not read yet. A streamed sound keeps its file for its voices, unless the
// implementation took it.
static bool read_item(void *payload, uint32_t) {
    sound_read *read = payload;
    cog_audio_sound *sound = read->sound;
    if (!__atomic_load_n(&sound->released, __ATOMIC_ACQUIRE)) {
        char why[COG_DECODER_WHY_SIZE];
        cog_decoder_answer answer = sound->streamed ? open_file(read, why) : read_whole(read, why);
        if (answer == COG_DECODER_WORKING) return false;
        if (answer == COG_DECODER_DONE) {
            // Before it reads READY, so a mix rendered after that starts its voices.
            __atomic_store_n(&sound->state, COG_RESOURCE_READY, __ATOMIC_RELEASE);
            core_api->resource_ready(sound->handle, sound);
        } else {
            __atomic_store_n(&sound->state, COG_RESOURCE_FAILED, __ATOMIC_RELEASE);
            core_api->resource_failed(sound->handle, sound, "%s", why);
        }
    }
    // Given up while a decoder worked, or done: the file goes after what reads it.
    cog_decoder_close_stream(&read->stream);
    cog_decoder_release_sound(&read->decoded);
    core_api->free(read);
    if (!sound->streamed) {
        core_api->free(sound->file);
        sound->file = nullptr;
    }
    cog_audio_sound_drop(sound);
    return true;
}

cog_sound audio_sound_create(cog_resource res, cog_bytes data, const cog_sound_desc *desc) {
    if (!res.id) return (cog_sound){};
    const cog_sound_streaming streaming = desc ? desc->streaming : COG_SOUND_STREAM_BY_LENGTH;
    if ((uint32_t)streaming > COG_SOUND_STREAM_NEVER) {
        core_api->fail_at_call("audio_api->sound_create", "streaming is no cog_sound_streaming");
        return (cog_sound){};
    }
    if (!data.ptr && data.size) {
        core_api->fail_at_call("audio_api->sound_create", "data.ptr is NULL with a size of %zu", data.size);
        return (cog_sound){};
    }
    cog_audio_sound *sound = core_api->alloc(sizeof *sound);
    *sound = (cog_audio_sound){.handle = res.id,
                               .refs = 2,
                               .state = COG_RESOURCE_PENDING,
                               .streamed = streaming != COG_SOUND_STREAM_NEVER,
                               .file_size = data.size};
    if (data.size) sound->file = memcpy(core_api->alloc(data.size), data.ptr, data.size);
    uint64_t handle =
        core_api->resource_put(res, &sound_resource, sound, COG_RESOURCE_PENDING, "audio_api->sound_create");
    if (!handle) {
        // Refused: its handle let it go already, and no decode follows.
        cog_audio_sound_drop(sound);
        return (cog_sound){};
    }
    sound_read *read = core_api->alloc(sizeof *read);
    *read = (sound_read){.sound = sound, .is_by_length = streaming == COG_SOUND_STREAM_BY_LENGTH};
    core_api->job_release(core_api->job_run(read_item, read, 1, COG_JOB_BACKGROUND));
    return (cog_sound){handle};
}

static void read_stream(cog_json *in, void *desc) {
    ((cog_sound_desc *)desc)->streaming = cog_json_read_bool(in) ? COG_SOUND_STREAM_ALWAYS : COG_SOUND_STREAM_NEVER;
}

bool audio_sound_read_traits(cog_resource res, const char *path, cog_bytes traits, cog_sound_desc *desc) {
    static const cog_trait known[] = {{"stream", read_stream}};
    return cog_traits_read("audio_api->sound_read_traits", res, path, traits, known, sizeof known / sizeof *known,
                           desc);
}

float audio_sound_get_duration(cog_sound sound) {
    // A stale handle is logged first, outside the lock; then, under it, the sound stays while its format is read.
    cog_resource_state state;
    if (!core_api->resource_object(sound.id, &sound_resource, "audio_api->sound_get_duration", &state, nullptr))
        return 0;
    float duration = 0;
    core_api->mutex_lock(&lock);
    const cog_audio_sound *s = core_api->resource_object(sound.id, &sound_resource, nullptr, &state, nullptr);
    if (s && __atomic_load_n(&s->state, __ATOMIC_ACQUIRE) == COG_RESOURCE_READY && s->sample_rate)
        duration = (float)((double)s->frame_count / s->sample_rate);
    core_api->mutex_unlock(&lock);
    return duration;
}

cog_resource_state audio_sound_get_state(cog_sound sound) {
    cog_resource_state state;
    core_api->resource_object(sound.id, &sound_resource, "audio_api->sound_get_state", &state, nullptr);
    return state;
}

cog_sound audio_sound_get(const char *id) {
    return (cog_sound){core_api->resource_get(id, &sound_resource, "audio_api->sound_get", nullptr).id};
}

void audio_sound_destroy(cog_sound sound) {
    core_api->resource_destroy(sound.id, &sound_resource, "audio_api->sound_destroy");
}
