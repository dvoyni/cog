// Sounds created from any thread into their handles, decoded in a background job item, their states, the gets and
// destroys (api.md, audio and Resources; architecture.md, Audio, Resources and Errors; audio.h). Ogg Vorbis, MP3,
// streaming and durations come with #1578.
//
// A sound starts with two references, its handle's and its decode's; each voice of it the mix holds takes another.
// Taking one by its handle and the handle's destroy giving up its own go under one lock, so a sound looked up is never
// freed before its reference is taken.

#include "audio/audio.h"
#include "core/core.h"
#include "cog.h"

#include <inttypes.h>
#include <string.h>

static cog_mutex lock;

void cog_audio_sound_drop(cog_audio_sound *sound) {
    if (__atomic_sub_fetch(&sound->refs, 1, __ATOMIC_ACQ_REL)) return;
    cog_free(sound->file);
    cog_free(sound->frames);
    cog_free(sound);
}

// The handle lets its sound go: unloaded, failed, destroyed, or its create refused or dropped.
static void release(void *object) {
    cog_audio_sound *sound = object;
    cog_mutex_lock(&lock);
    __atomic_store_n(&sound->released, true, __ATOMIC_RELEASE);
    cog_audio_sound_drop(sound);
    cog_mutex_unlock(&lock);
}

static const cog_resource_type sound_resource = {.name = "sound", .destroy = release};

cog_audio_sound *cog_audio_sound_take(uint64_t handle, const char *call, cog_resource_state *state) {
    cog_mutex_lock(&lock);
    cog_audio_sound *sound = cog_resource_object(handle, &sound_resource, call, state, nullptr);
    if (sound && *state != COG_RESOURCE_FAILED) __atomic_add_fetch(&sound->refs, 1, __ATOMIC_RELAXED);
    cog_mutex_unlock(&lock);
    if (sound && *state == COG_RESOURCE_FAILED) {
        cog_fail_at_call(call, "sound 0x%016" PRIx64 " failed", handle);
        return nullptr;
    }
    return sound;
}

// A background job's item: decodes the sound, unless its handle let it go first, and gives up the decode's reference.
static bool decode(void *payload, uint32_t) {
    cog_audio_sound *sound = payload;
    if (!__atomic_load_n(&sound->released, __ATOMIC_ACQUIRE)) {
        char why[cog_audio_why_size];
        if (cog_audio_decode(sound, why)) {
            // Before it reads READY, so a mix rendered after that starts its voices.
            __atomic_store_n(&sound->state, COG_RESOURCE_READY, __ATOMIC_RELEASE);
            cog_resource_ready(sound->handle, sound);
        } else {
            __atomic_store_n(&sound->state, COG_RESOURCE_FAILED, __ATOMIC_RELEASE);
            cog_resource_failed(sound->handle, sound, "%s", why);
        }
    }
    cog_free(sound->file);
    sound->file = nullptr;
    cog_audio_sound_drop(sound);
    return true;
}

cog_sound cog_sound_create(cog_resource res, cog_bytes data, bool stream) {
    if (!res.id) return (cog_sound){};
    if (stream) {
        cog_fail_at_call(__func__, "streaming is not supported yet");
        return (cog_sound){};
    }
    if (!data.ptr && data.size) {
        cog_fail_at_call(__func__, "data.ptr is NULL with a size of %zu", data.size);
        return (cog_sound){};
    }
    cog_audio_sound *sound = cog_alloc(sizeof *sound);
    *sound = (cog_audio_sound){.handle = res.id, .refs = 2, .state = COG_RESOURCE_PENDING, .file_size = data.size};
    if (data.size) sound->file = memcpy(cog_alloc(data.size), data.ptr, data.size);
    uint64_t handle = cog_resource_put(res, &sound_resource, sound, COG_RESOURCE_PENDING, __func__);
    if (!handle) {
        // Refused: its handle let it go already, and no decode follows.
        cog_audio_sound_drop(sound);
        return (cog_sound){};
    }
    cog_job_release(cog_job_run(decode, sound, 1, COG_JOB_BACKGROUND));
    return (cog_sound){handle};
}

cog_resource_state cog_sound_get_state(cog_sound sound) {
    cog_resource_state state;
    cog_resource_object(sound.id, &sound_resource, __func__, &state, nullptr);
    return state;
}

cog_sound cog_sound_get(const char *id) {
    return (cog_sound){cog_resource_get(id, &sound_resource, __func__, nullptr).id};
}

void cog_sound_destroy(cog_sound sound) {
    cog_resource_destroy(sound.id, &sound_resource, __func__);
}
