// Voices: a sound played from any thread, its voice's handle returned at once and the voice queued to the mix, which
// ends it, its handle going stale; the calls that change a voice, queued for the mix to apply before its next render;
// what a voice renders, from its decoded sound's frames or its streamed sound's stream; and the fades voices and buses
// share (api.md, audio; architecture.md, Audio, Resources and Errors; audio.h). Spatial voices come with #1545.

#include "audio/audio.h"
#include "core/core.h"
#include "cog.h"

#include <math.h>
#include <string.h>

// Voices end by themselves, so a stale one is no mistake.
static cog_handles voices = {.name = "voice", .silent = true};

// ---- Calls queued: the mix swaps the two lists under the lock, so callers alone grow them.

typedef enum change_kind { STOP, VOLUME, PITCH, PAN, PAUSE } change_kind;

typedef struct change {
    uint64_t voice;
    change_kind kind;
    float value, fade_seconds;
} change;

typedef struct change_list {
    change *items;
    uint32_t count, capacity;
} change_list;

static struct {
    cog_mutex lock; // guards queued
    change_list queued, applying;
} changes;

static void queue(cog_voice voice, change c) {
    c.voice = voice.id;
    cog_mutex_lock(&changes.lock);
    change_list *list = &changes.queued;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->items = cog_realloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = c;
    cog_mutex_unlock(&changes.lock);
}

bool cog_audio_at_least_0(float value, const char *name, const char *call) {
    if (value >= 0 && isfinite(value)) return true;
    cog_fail_at_call(call, "%s is %g, not 0 or more", name, (double)value);
    return false;
}

static bool pan_valid(float pan, const char *name, const char *call) {
    if (pan >= -1 && pan <= 1) return true;
    cog_fail_at_call(call, "%s is %g, not from -1 to 1", name, (double)pan);
    return false;
}

static bool pitch_valid(float pitch, const char *call) {
    if (pitch > 0 && isfinite(pitch)) return true;
    cog_fail_at_call(call, "pitch is %g, not more than 0", (double)pitch);
    return false;
}

// ---- The calls.

cog_voice cog_sound_play(cog_sound sound, const cog_voice_desc *desc) {
    if (!sound.id) return (cog_voice){};
    cog_voice_desc d = desc ? *desc : (cog_voice_desc){};
    if (!cog_audio_at_least_0(d.volume, "desc->volume", __func__) ||
        !cog_audio_at_least_0(d.pitch, "desc->pitch", __func__) || !pan_valid(d.pan, "desc->pan", __func__) ||
        !cog_audio_bus_check(d.bus.id, __func__))
        return (cog_voice){};
    cog_resource_state state;
    cog_audio_sound *taken = cog_audio_sound_take(sound.id, __func__, &state);
    if (state == COG_RESOURCE_FAILED) return (cog_voice){};
    cog_audio_voice *voice = cog_alloc(sizeof *voice);
    float volume = d.volume ? d.volume : 1;
    *voice = (cog_audio_voice){
        .sound_handle = sound.id,
        .sound = taken,
        .bus_handle = d.bus.id,
        .fade = {.volume = volume, .gain = volume},
        .pitch = d.pitch ? d.pitch : 1,
        .pan = d.pan,
        .loop = d.loop,
    };
    uint64_t handle = voice->handle = cog_handle_make(&voices, voice);
    cog_audio_mix_add(voice);
    return (cog_voice){handle};
}

void cog_voice_stop(cog_voice voice, float fade_seconds) {
    if (voice.id && cog_audio_at_least_0(fade_seconds, "fade_seconds", __func__))
        queue(voice, (change){.kind = STOP, .fade_seconds = fade_seconds});
}

void cog_voice_set_volume(cog_voice voice, float volume, float fade_seconds) {
    if (voice.id && cog_audio_at_least_0(volume, "volume", __func__) &&
        cog_audio_at_least_0(fade_seconds, "fade_seconds", __func__))
        queue(voice, (change){.kind = VOLUME, .value = volume, .fade_seconds = fade_seconds});
}

void cog_voice_set_pitch(cog_voice voice, float pitch) {
    if (voice.id && pitch_valid(pitch, __func__)) queue(voice, (change){.kind = PITCH, .value = pitch});
}

void cog_voice_set_pan(cog_voice voice, float pan) {
    if (voice.id && pan_valid(pan, "pan", __func__)) queue(voice, (change){.kind = PAN, .value = pan});
}

void cog_voice_set_paused(cog_voice voice, bool paused) {
    if (voice.id) queue(voice, (change){.kind = PAUSE, .value = paused});
}

bool cog_voice_is_playing(cog_voice voice) {
    return cog_handle_get(&voices, voice.id, __func__, nullptr);
}

void cog_audio_voice_end(cog_audio_voice *voice) {
    cog_handle_retire(&voices, voice->handle, nullptr);
    if (voice->stream) cog_audio_stream_drop(voice->stream);
    if (voice->sound) cog_audio_sound_drop(voice->sound);
    cog_free(voice);
}

// ---- Fades, the rendering thread's.

void cog_audio_fade_to(cog_audio_fade *fade, float volume, float seconds, uint32_t rate) {
    double frames = round((double)seconds * rate);
    fade->from = fade->gain;
    fade->volume = volume;
    fade->frames = frames < 0x1p63 ? (uint64_t)frames : UINT64_C(1) << 63;
    fade->done = 0;
    if (!fade->frames) fade->gain = volume;
}

float cog_audio_fade_next(cog_audio_fade *fade) {
    if (fade->done < fade->frames) {
        fade->done++;
        double t = (double)fade->done / (double)fade->frames;
        fade->gain = cog_audio_fade_over(fade) ? fade->volume : (float)(fade->from + (fade->volume - fade->from) * t);
    }
    return fade->gain;
}

// ---- Voices, the rendering thread's.

static void apply(cog_audio_voice *voice, const change *c, uint32_t rate) {
    switch (c->kind) {
    case STOP:
        // A voice that renders nothing has nothing to fade.
        voice->stopping = true;
        if (!voice->playing || voice->paused || cog_audio_bus_paused(voice->bus)) {
            voice->ended = true;
        } else {
            cog_audio_fade_to(&voice->fade, 0, c->fade_seconds, rate);
            voice->ended = cog_audio_fade_over(&voice->fade);
        }
        break;
    case VOLUME:
        // A stop's fade goes on to its end.
        if (!voice->stopping) cog_audio_fade_to(&voice->fade, c->value, c->fade_seconds, rate);
        break;
    case PITCH: voice->pitch = c->value; break;
    case PAN: voice->pan = c->value; break;
    case PAUSE: voice->paused = c->value; break;
    }
}

void cog_audio_voices_apply(uint32_t rate) {
    cog_mutex_lock(&changes.lock);
    change_list applying = changes.queued;
    changes.queued = changes.applying;
    changes.queued.count = 0;
    changes.applying = applying;
    cog_mutex_unlock(&changes.lock);
    for (uint32_t i = 0; i < applying.count; i++) {
        // Only this thread ends voices, so one read live here stays until it is done with.
        cog_audio_voice *voice = cog_handle_get(&voices, applying.items[i].voice, nullptr, nullptr);
        if (voice) apply(voice, &applying.items[i], rate);
    }
}

void cog_audio_pan_gains(uint32_t channels, float pan, float gains[2]) {
    constexpr float quarter_pi = 3.14159265358979323846f / 4;
    if (channels == 1) {
        gains[0] = sinf((1 - pan) * quarter_pi);
        gains[1] = sinf((1 + pan) * quarter_pi);
    } else {
        gains[0] = pan > 0 ? 1 - pan : 1;
        gains[1] = pan < 0 ? 1 + pan : 1;
    }
}

uint32_t cog_audio_voice_read(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate) {
    if (voice->ended) return 0;
    if (voice->paused) {
        memset(out, 0, (size_t)frames * 2 * sizeof *out);
        return frames;
    }
    const cog_audio_sound *sound = voice->sound;
    const uint32_t channels = sound->channels;
    const uint64_t count = sound->frame_count;
    if (!count) {
        voice->ended = true;
        return 0;
    }
    const double step = (double)voice->pitch * sound->sample_rate / rate;
    float pan[2];
    cog_audio_pan_gains(channels, voice->pan, pan);
    uint32_t written = 0;
    while (written < frames && !voice->ended) {
        // The frame after this one: the first again for a loop, silence past the end otherwise.
        const bool last = voice->frame + 1 >= count && !voice->loop;
        const float *at, *next;
        if (!voice->stream) {
            at = sound->frames + voice->frame * channels;
            next = last ? nullptr : voice->frame + 1 < count ? at + channels : sound->frames;
        } else if (!cog_audio_stream_frames(voice->stream, last, &at, &next)) {
            // Its stream has not decoded them yet: silence, holding its place and its fade until it has.
            memset(out + written * 2, 0, (size_t)(frames - written) * 2 * sizeof *out);
            return frames;
        }
        float t = (float)voice->between, gain = cog_audio_fade_next(&voice->fade);
        // A stop ends its voice with its fade.
        voice->ended = voice->stopping && cog_audio_fade_over(&voice->fade);
        for (uint32_t side = 0; side < 2; side++) {
            uint32_t c = channels == 1 ? 0 : side;
            float a = at[c], b = next ? next[c] : 0;
            out[written * 2 + side] = cog_lerp(a, b, t) * gain * pan[side];
        }
        written++;
        // A sound that does not loop ends with its last frame.
        voice->between += step;
        if (voice->between >= 1) {
            double whole = floor(voice->between), to = (double)voice->frame + whole;
            voice->between -= whole;
            if (voice->stream) cog_audio_stream_advance(voice->stream, (uint64_t)whole);
            if (to >= (double)count) {
                if (!voice->loop) voice->ended = true;
                to = voice->loop ? fmod(to, (double)count) : (double)count - 1;
            }
            voice->frame = (uint64_t)to;
        }
    }
    return written;
}
