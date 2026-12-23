// Sounds created from any thread into their handles, decoded, or their format read when streamed, in a background job
// item, unless the implementation decodes them itself, their states, durations, gets and destroys (api.md, audio and
// Resources; architecture.md, Audio, Resources and Errors; base.h); and audio's loaders, which create them from files.
//
// A sound starts with two references, its handle's and its read's; each voice of it the mix holds takes another.
// Taking one by its handle and the handle's destroy giving up its own go under one lock, so a sound looked up is never
// freed before its reference is taken.

#include "audio/api.h"
#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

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

// Reads sound's file with cog's decoders: its format, and all of its frames if decode_frames holds. False, with why,
// if it does not.
static bool read_file(cog_audio_sound *sound, bool decode_frames, char why[cog_audio_why_size]) {
    cog_audio_format format;
    cog_audio_reader *reader = cog_audio_reader_open(sound->file, sound->file_size, &format, why);
    if (!reader) return false;
    bool read = true;
    if (decode_frames) {
        float *frames = core_api->alloc((format.frame_count ? format.frame_count : 1) * format.channels * sizeof *frames);
        read = cog_audio_reader_read(reader, frames, format.frame_count, &format.frame_count, why);
        if (read) sound->frames = frames;
        else core_api->free(frames);
    }
    cog_audio_reader_close(reader);
    sound->frame_count = format.frame_count;
    sound->channels = format.channels;
    sound->sample_rate = format.sample_rate;
    return read;
}

// Reads sound's file: READY once read, FAILED, with why, if it does not read, and PENDING while the implementation
// decodes a decoded sound itself, as the browser does on the web, which cog's decoders decode only if it leaves it to
// them. They read its format first, so a file of none of cog's formats fails the same everywhere, and its duration is
// the file's own, not the length of a decode at the mix's rate.
static cog_resource_state read_sound(cog_audio_sound *sound, char why[cog_audio_why_size]) {
    if (sound->streamed) {
        if (!read_file(sound, false, why)) return COG_RESOURCE_FAILED;
        if (cog_audio_hooks.take_file) cog_audio_hooks.take_file(sound);
        return COG_RESOURCE_READY;
    }
    if (cog_audio_hooks.decode_sound) {
        if (!sound->sample_rate && !read_file(sound, false, why)) return COG_RESOURCE_FAILED;
        if (!cog_audio_hooks.decode_sound(sound)) return COG_RESOURCE_PENDING;
        if (sound->buffer) return COG_RESOURCE_READY;
    }
    if (!read_file(sound, true, why)) return COG_RESOURCE_FAILED;
    if (cog_audio_hooks.take_frames) cog_audio_hooks.take_frames(sound);
    return COG_RESOURCE_READY;
}

// A background job's item: reads the sound, unless its handle let it go first, and gives up the read's reference,
// called again the next frame while the implementation decodes it. A streamed sound keeps its file for its voices,
// unless the implementation took it.
static bool read_item(void *payload, uint32_t) {
    cog_audio_sound *sound = payload;
    if (!__atomic_load_n(&sound->released, __ATOMIC_ACQUIRE)) {
        char why[cog_audio_why_size];
        cog_resource_state state = read_sound(sound, why);
        if (state == COG_RESOURCE_PENDING) return false;
        if (state == COG_RESOURCE_READY) {
            // Before it reads READY, so a mix rendered after that starts its voices.
            __atomic_store_n(&sound->state, COG_RESOURCE_READY, __ATOMIC_RELEASE);
            core_api->resource_ready(sound->handle, sound);
        } else {
            __atomic_store_n(&sound->state, COG_RESOURCE_FAILED, __ATOMIC_RELEASE);
            core_api->resource_failed(sound->handle, sound, "%s", why);
        }
    }
    if (!sound->streamed) {
        core_api->free(sound->file);
        sound->file = nullptr;
    }
    cog_audio_sound_drop(sound);
    return true;
}

cog_sound audio_sound_create(cog_resource res, cog_bytes data, bool stream) {
    if (!res.id) return (cog_sound){};
    if (!data.ptr && data.size) {
        core_api->fail_at_call("audio_api->sound_create", "data.ptr is NULL with a size of %zu", data.size);
        return (cog_sound){};
    }
    cog_audio_sound *sound = core_api->alloc(sizeof *sound);
    *sound = (cog_audio_sound){.handle = res.id, .refs = 2, .state = COG_RESOURCE_PENDING, .streamed = stream,
                                .file_size = data.size};
    if (data.size) sound->file = memcpy(core_api->alloc(data.size), data.ptr, data.size);
    uint64_t handle =
        core_api->resource_put(res, &sound_resource, sound, COG_RESOURCE_PENDING, "audio_api->sound_create");
    if (!handle) {
        // Refused: its handle let it go already, and no decode follows.
        cog_audio_sound_drop(sound);
        return (cog_sound){};
    }
    core_api->job_release(core_api->job_run(read_item, sound, 1, COG_JOB_BACKGROUND));
    return (cog_sound){handle};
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

// ---- loaders, each reaching audio through the registry

// Sounds: a sound, streamed when its file is larger than COG_SOUND_STREAM_SIZE.
static void load_sound(void *, cog_resource res, const char *, cog_bytes file, bool) {
    audio_api->sound_create(res, file, file.size > COG_SOUND_STREAM_SIZE);
}

void cog_audio_register_loaders(void) {
    static const char *const patterns[] = {"*.ogg", "*.mp3", "*.wav"};
    for (size_t i = 0; i < sizeof patterns / sizeof *patterns; i++)
        cog_plugin_register_loader(patterns[i], true, load_sound, nullptr);
}
