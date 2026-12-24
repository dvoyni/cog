// Voices: a sound played from any thread, its voice's handle returned at once and the voice queued to the mix, which
// ends it, its handle going stale, or a voice of the game's own created so, silent until played and played again
// whenever the game likes, which the mix ends once it is destroyed; the calls that change a voice, queued for the mix
// to apply before its next render; what a voice renders, from its decoded sound's frames or its streamed sound's
// stream; the fades voices and buses share; the listener spatial voices are heard by; and the voices there are, with
// what the mix last showed of each (api.md, audio; architecture.md, Audio, Resources and Errors; base.h).

#include "audio/builtin/base/base.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// Voices end by themselves, so a stale one is no mistake. A voice found by its handle stays while the calls' lock is
// held, since the mix retires its handle under it before it frees the voice.
static cog_handles voices_made = {.name = "voice", .silent = true};

// ---- Calls queued: the mix swaps the two lists under the lock, so callers alone grow them.

typedef enum change_kind { PLAY, STOP, DESTROY, VOLUME, PITCH, PAN, PAUSE, POSITION } change_kind;

typedef struct change {
    uint64_t voice;
    change_kind kind;
    union {
        struct {
            float value, fade_seconds;
        };
        cog_vec3 position;
    };
} change;

typedef struct change_list {
    change *items;
    uint32_t count, capacity;
} change_list;

static struct {
    cog_mutex lock; // guards queued, listener, first_made and last_made, and each voice's fields the game reads
    change_list queued, applying;
    cog_audio_listener listener; // the last set, applied with the calls queued
    cog_audio_voice *first_made, *last_made;
} changes = {.listener.orientation.w = 1};

// The listener the rendering thread hears spatial voices by.
static cog_audio_listener listener = {.orientation.w = 1};

// Queues c for voice, the lock held.
static void queue_locked(cog_voice voice, change c) {
    c.voice = voice.id;
    change_list *list = &changes.queued;
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 16;
        list->items = core_api->realloc(list->items, list->capacity * sizeof *list->items);
    }
    list->items[list->count++] = c;
}

static void queue(cog_voice voice, change c) {
    core_api->mutex_lock(&changes.lock);
    queue_locked(voice, c);
    core_api->mutex_unlock(&changes.lock);
}

bool cog_audio_at_least_0(float value, const char *name, const char *call) {
    if (value >= 0 && isfinite(value)) return true;
    core_api->fail_at_call(call, "%s is %g, not 0 or more", name, (double)value);
    return false;
}

static bool pan_valid(float pan, const char *name, const char *call) {
    if (pan >= -1 && pan <= 1) return true;
    core_api->fail_at_call(call, "%s is %g, not from -1 to 1", name, (double)pan);
    return false;
}

static bool pitch_valid(float pitch, const char *call) {
    if (pitch > 0 && isfinite(pitch)) return true;
    core_api->fail_at_call(call, "pitch is %g, not more than 0", (double)pitch);
    return false;
}

static bool finite(cog_vec3 v, const char *name, const char *call) {
    if (isfinite(v.x) && isfinite(v.y) && isfinite(v.z)) return true;
    core_api->fail_at_call(call, "%s is (%g, %g, %g), not finite", name, (double)v.x, (double)v.y, (double)v.z);
    return false;
}

// Fills in the desc's default distances, and fails call unless they are at least 0 with the minimum not above the
// maximum.
static bool distances_valid(cog_voice_desc *d, const char *call) {
    if (!d->min_distance) d->min_distance = 1;
    if (!d->max_distance) d->max_distance = 100;
    if (!cog_audio_at_least_0(d->min_distance, "desc->min_distance", call) ||
        !cog_audio_at_least_0(d->max_distance, "desc->max_distance", call))
        return false;
    if (d->min_distance <= d->max_distance) return true;
    core_api->fail_at_call(call, "desc->min_distance %g is more than desc->max_distance %g", (double)d->min_distance,
                     (double)d->max_distance);
    return false;
}

// ---- The voices there are, in the order made, the lock held.

static void add_made(cog_audio_voice *voice) {
    voice->made_before = changes.last_made;
    if (changes.last_made) changes.last_made->made_after = voice;
    else changes.first_made = voice;
    changes.last_made = voice;
}

static void remove_made(cog_audio_voice *voice) {
    if (voice->made_before) voice->made_before->made_after = voice->made_after;
    else changes.first_made = voice->made_after;
    if (voice->made_after) voice->made_after->made_before = voice->made_before;
    else changes.last_made = voice->made_before;
}

// Whether voice is the mix's alone, which ends it at its next render: destroyed, or its sound or its bus.
static bool is_gone(const cog_audio_voice *voice) {
    return voice->destroying || cog_audio_sound_is_gone(voice->sound_handle) || !cog_audio_bus_of(voice->bus_handle);
}

// ---- The calls.

// A voice of sound by desc, queued to the mix: played at once, or kept, the game's own, until played. 0, failing call,
// for a desc out of range, a destroyed bus or a failed sound.
static cog_voice make(cog_sound sound, const cog_voice_desc *desc, bool kept, const char *call) {
    if (!sound.id) return (cog_voice){};
    cog_voice_desc d = desc ? *desc : (cog_voice_desc){};
    if (!cog_audio_at_least_0(d.volume, "desc->volume", call) || !cog_audio_at_least_0(d.pitch, "desc->pitch", call) ||
        !pan_valid(d.pan, "desc->pan", call) || !cog_audio_bus_check(d.bus.id, call))
        return (cog_voice){};
    if (!distances_valid(&d, call) || !finite(d.position, "desc->position", call)) return (cog_voice){};
    cog_resource_state state;
    cog_audio_sound *taken = cog_audio_sound_take(sound.id, call, &state);
    if (state == COG_RESOURCE_FAILED) return (cog_voice){};
    cog_audio_voice *voice = core_api->alloc(sizeof *voice);
    float volume = d.volume ? d.volume : 1;
    *voice = (cog_audio_voice){
        .sound_handle = sound.id,
        .sound = taken,
        .bus_handle = d.bus.id,
        .kept = kept,
        .running = !kept,
        .sounding = !kept,
        .fade = {.volume = volume, .gain = volume},
        .volume = volume,
        .pitch = d.pitch ? d.pitch : 1,
        .pan = d.pan,
        .loop = d.loop,
        .spatial = d.spatial,
        .position = d.position,
        .min_distance = d.min_distance,
        .max_distance = d.max_distance,
        .seen_volume = volume,
    };
    core_api->mutex_lock(&changes.lock);
    uint64_t handle = voice->handle = core_api->handle_make(&voices_made, voice);
    add_made(voice);
    core_api->mutex_unlock(&changes.lock);
    cog_audio_hooks.add_voice(voice);
    return (cog_voice){handle};
}

cog_voice audio_sound_play(cog_sound sound, const cog_voice_desc *desc) {
    return make(sound, desc, false, "audio_api->sound_play");
}

cog_voice audio_voice_create(cog_sound sound, const cog_voice_desc *desc) {
    return make(sound, desc, true, "audio_api->voice_create");
}

void audio_voice_play(cog_voice voice) {
    core_api->mutex_lock(&changes.lock);
    cog_audio_voice *v = cog_handle_get(&voices_made, voice.id, "audio_api->voice_play", nullptr);
    if (v && !v->destroying) {
        v->sounding = true;
        __atomic_add_fetch(&v->plays_queued, 1, __ATOMIC_ACQ_REL);
        queue_locked(voice, (change){.kind = PLAY});
    }
    core_api->mutex_unlock(&changes.lock);
}

void audio_voice_destroy(cog_voice voice) {
    core_api->mutex_lock(&changes.lock);
    cog_audio_voice *v = cog_handle_get(&voices_made, voice.id, "audio_api->voice_destroy", nullptr);
    if (v && !v->destroying) {
        v->sounding = false;
        v->destroying = true;
        queue_locked(voice, (change){.kind = DESTROY});
    }
    core_api->mutex_unlock(&changes.lock);
}

void audio_voice_stop(cog_voice voice, float fade_seconds) {
    if (voice.id && cog_audio_at_least_0(fade_seconds, "fade_seconds", "audio_api->voice_stop"))
        queue(voice, (change){.kind = STOP, .fade_seconds = fade_seconds});
}

void audio_voice_set_volume(cog_voice voice, float volume, float fade_seconds) {
    if (voice.id && cog_audio_at_least_0(volume, "volume", "audio_api->voice_set_volume") &&
        cog_audio_at_least_0(fade_seconds, "fade_seconds", "audio_api->voice_set_volume"))
        queue(voice, (change){.kind = VOLUME, .value = volume, .fade_seconds = fade_seconds});
}

void audio_voice_set_pitch(cog_voice voice, float pitch) {
    if (voice.id && pitch_valid(pitch, "audio_api->voice_set_pitch"))
        queue(voice, (change){.kind = PITCH, .value = pitch});
}

void audio_voice_set_pan(cog_voice voice, float pan) {
    if (voice.id && pan_valid(pan, "pan", "audio_api->voice_set_pan"))
        queue(voice, (change){.kind = PAN, .value = pan});
}

void audio_voice_set_paused(cog_voice voice, bool paused) {
    if (voice.id) queue(voice, (change){.kind = PAUSE, .value = paused});
}

void audio_voice_set_position(cog_voice voice, cog_vec3 position) {
    if (voice.id && finite(position, "position", "audio_api->voice_set_position"))
        queue(voice, (change){.kind = POSITION, .position = position});
}

void audio_set_listener(cog_vec3 position, cog_quat orientation) {
    if (!finite(position, "position", "audio_api->set_listener")) return;
    if (!(isfinite(orientation.x) && isfinite(orientation.y) && isfinite(orientation.z) && isfinite(orientation.w))) {
        core_api->fail_at_call("audio_api->set_listener", "orientation is (%g, %g, %g, %g), not finite",
                               (double)orientation.x, (double)orientation.y, (double)orientation.z,
                               (double)orientation.w);
        return;
    }
    core_api->mutex_lock(&changes.lock);
    changes.listener = (cog_audio_listener){position, orientation};
    core_api->mutex_unlock(&changes.lock);
}

bool audio_voice_is_playing(cog_voice voice) {
    core_api->mutex_lock(&changes.lock);
    const cog_audio_voice *v = cog_handle_get(&voices_made, voice.id, "audio_api->voice_is_playing", nullptr);
    bool sounding = v && v->sounding;
    core_api->mutex_unlock(&changes.lock);
    return sounding;
}

uint32_t audio_get_voices(cog_voice *out_voices, uint32_t capacity) {
    if (!out_voices && capacity) {
        core_api->fail_at_call("audio_api->get_voices", "out_voices is NULL with a capacity of %" PRIu32, capacity);
        return 0;
    }
    uint32_t count = 0;
    core_api->mutex_lock(&changes.lock);
    for (const cog_audio_voice *voice = changes.first_made; voice; voice = voice->made_after) {
        if (is_gone(voice)) continue;
        if (count < capacity) out_voices[count] = (cog_voice){voice->handle};
        count++;
    }
    core_api->mutex_unlock(&changes.lock);
    return count;
}

bool audio_voice_get_info(cog_voice voice, cog_voice_info *out_info) {
    if (!out_info) {
        core_api->fail_at_call("audio_api->voice_get_info", "out_info is NULL");
        return false;
    }
    core_api->mutex_lock(&changes.lock);
    const cog_audio_voice *v = cog_handle_get(&voices_made, voice.id, "audio_api->voice_get_info", nullptr);
    bool is_there = v && !is_gone(v);
    if (is_there) {
        float place = cog_audio_hooks.get_place ? cog_audio_hooks.get_place(v) : v->seen_place;
        *out_info = (cog_voice_info){
            .sound = {v->sound_handle},
            .bus = {v->bus_handle},
            .place = v->sounding ? place : 0,
            .volume = v->seen_volume,
            .is_playing = v->sounding,
            .is_looping = v->loop,
            .is_paused = v->is_seen_paused,
        };
    }
    core_api->mutex_unlock(&changes.lock);
    return is_there;
}

// ---- Runs, the rendering thread's: what both mixes do with their voices, each making and releasing its own nodes.

// Lets go of voice's run: the mix's node, and its stream.
static void unplay(cog_audio_voice *voice, const cog_audio_runs *runs) {
    if (voice->playing) runs->release(voice);
    voice->playing = nullptr;
    if (voice->stream) cog_audio_stream_drop(voice->stream);
    voice->stream = nullptr;
}

bool cog_audio_voice_ends_before_render(cog_audio_voice *voice, const cog_audio_runs *runs) {
    if (voice->gone || voice->ended) return true;
    if (!voice->sound) {
        cog_resource_state state;
        voice->sound = cog_audio_sound_take(voice->sound_handle, nullptr, &state);
        if (!voice->sound) return voice->gone = state != COG_RESOURCE_PENDING;
    }
    if (__atomic_load_n(&voice->sound->released, __ATOMIC_ACQUIRE)) return voice->gone = true;
    uint32_t state = __atomic_load_n(&voice->sound->state, __ATOMIC_ACQUIRE);
    if (state == COG_RESOURCE_FAILED) return voice->gone = true;
    if (voice->replay) {
        // A run anew from its sound's first frame, at its volume.
        unplay(voice, runs);
        voice->replay = false;
        voice->running = true;
        voice->frame = 0;
        voice->between = 0;
        cog_audio_fade_to(&voice->fade, voice->volume, 0, 1);
    }
    if (!voice->running) return false;
    return !(voice->playing || state == COG_RESOURCE_PENDING || runs->start(voice));
}

void cog_audio_voices_end_where(cog_audio_voice **voices, bool (*ends)(cog_audio_voice *voice),
                                const cog_audio_runs *runs) {
    for (cog_audio_voice **at = voices; *at;) {
        cog_audio_voice *voice = *at;
        if (!ends(voice)) {
            at = &voice->next;
            continue;
        }
        unplay(voice, runs);
        if (voice->kept && !voice->gone) {
            // It waits to be played again, sounding still if a play is queued.
            voice->running = voice->stopping = voice->ended = false;
            core_api->mutex_lock(&changes.lock);
            voice->sounding = __atomic_load_n(&voice->plays_queued, __ATOMIC_ACQUIRE) > 0;
            core_api->mutex_unlock(&changes.lock);
            at = &voice->next;
            continue;
        }
        *at = voice->next;
        core_api->mutex_lock(&changes.lock);
        core_api->handle_retire(&voices_made, voice->handle, nullptr);
        remove_made(voice);
        core_api->mutex_unlock(&changes.lock);
        if (voice->sound) cog_audio_sound_drop(voice->sound);
        core_api->free(voice);
    }
}

void cog_audio_voices_show(cog_audio_voice *voices) {
    if (!voices) return;
    core_api->mutex_lock(&changes.lock);
    for (cog_audio_voice *voice = voices; voice; voice = voice->next) {
        double frame = (double)voice->frame + voice->between;
        voice->seen_place = voice->playing ? (float)(frame / voice->sound->sample_rate) : 0;
        voice->seen_volume = voice->volume;
        voice->is_seen_paused = voice->paused || cog_audio_bus_paused(voice->bus);
    }
    core_api->mutex_unlock(&changes.lock);
}

// ---- Fades, the rendering thread's.

void cog_audio_fade_to(cog_audio_fade *fade, float volume, float seconds, uint32_t rate) {
    double frames = round((double)seconds * rate);
    fade->from = fade->gain;
    fade->volume = volume;
    fade->frames = frames < 0x1p63 ? (uint64_t)frames : UINT64_C(1) << 63;
    fade->done = 0;
    fade->begun++;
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
    case PLAY:
        __atomic_sub_fetch(&voice->plays_queued, 1, __ATOMIC_ACQ_REL);
        // A stop applied before it is forgotten.
        voice->replay = true;
        voice->stopping = voice->ended = false;
        break;
    case STOP:
        // A voice that renders nothing has nothing to fade, and a play not yet started is never heard.
        voice->stopping = true;
        if (!voice->playing || voice->replay || voice->paused || cog_audio_bus_paused(voice->bus) ||
            (voice->stream && !cog_audio_stream_has_begun(voice->stream))) {
            voice->replay = false;
            voice->ended = true;
        } else {
            cog_audio_fade_to(&voice->fade, 0, c->fade_seconds, rate);
            voice->ended = cog_audio_fade_over(&voice->fade);
        }
        break;
    case DESTROY: voice->gone = voice->ended = true; break;
    case VOLUME:
        // A stop's fade goes on to its end.
        if (voice->stopping) break;
        voice->volume = c->value;
        cog_audio_fade_to(&voice->fade, c->value, c->fade_seconds, rate);
        break;
    case PITCH: voice->pitch = c->value; break;
    case PAN: voice->pan = c->value; break;
    case PAUSE: voice->paused = c->value; break;
    case POSITION: voice->position = c->position; break;
    }
}

void cog_audio_voices_apply(uint32_t rate) {
    core_api->mutex_lock(&changes.lock);
    change_list applying = changes.queued;
    changes.queued = changes.applying;
    changes.queued.count = 0;
    changes.applying = applying;
    listener = changes.listener;
    core_api->mutex_unlock(&changes.lock);
    for (uint32_t i = 0; i < applying.count; i++) {
        // Only this thread ends voices, so one read live here stays until it is done with.
        cog_audio_voice *voice = cog_handle_get(&voices_made, applying.items[i].voice, nullptr, nullptr);
        // A voice gone, as its bus destroyed just before, is ended whatever its calls.
        if (voice && !voice->gone) apply(voice, &applying.items[i], rate);
    }
}

void cog_audio_voice_side_gains(const cog_audio_voice *voice, float gains[2]) {
    if (!voice->spatial) {
        cog_audio_pan_gains(voice->sound->channels, voice->pan, gains);
        return;
    }
    // A spatial voice pans its mono mix as a mono sound, with its gain from the listener folded into each side's.
    float gain, direction;
    cog_audio_spatialize(&listener, voice->position, voice->min_distance, voice->max_distance, &gain, &direction);
    cog_audio_pan_gains(1, direction, gains);
    gains[0] *= gain;
    gains[1] *= gain;
}

// The frame of its sound voice reads now and the one after it, in at and next, with next NULL after a last frame that
// does not loop: false while its stream has not decoded them yet.
static bool frames_at(cog_audio_voice *voice, const float **at, const float **next) {
    const cog_audio_sound *sound = voice->sound;
    const uint64_t count = sound->frame_count;
    // The frame after this one: the first again for a loop, silence past the end otherwise.
    const bool last = voice->frame + 1 >= count && !voice->loop;
    if (voice->stream) return cog_audio_stream_frames(voice->stream, last, at, next);
    *at = sound->frames + voice->frame * sound->channels;
    *next = last ? nullptr : voice->frame + 1 < count ? *at + sound->channels : sound->frames;
    return true;
}

// How far voice's place moves on each frame of a mix at rate, in its sound's frames: its pitch times its sound's rate
// over rate.
static double step_at(const cog_audio_voice *voice, uint32_t rate) {
    return (double)voice->pitch * voice->sound->sample_rate / rate;
}

// Writes the frame between at and next, t of the way from one to the other, to out, at channels: towards silence
// where next is NULL.
static void interpolate(const float *at, const float *next, float t, uint32_t channels, float *out) {
    for (uint32_t c = 0; c < channels; c++) out[c] = cog_lerp(at[c], next ? next[c] : 0, t);
}

// Moves voice's place on by step of its sound's frames: false once it has passed its last frame and does not loop.
static bool move_on(cog_audio_voice *voice, double step) {
    voice->between += step;
    if (voice->between < 1) return true;
    const uint64_t count = voice->sound->frame_count;
    double whole = floor(voice->between), to = (double)voice->frame + whole;
    voice->between -= whole;
    if (voice->stream) cog_audio_stream_advance(voice->stream, (uint64_t)whole);
    bool on = to < (double)count || voice->loop;
    if (to >= (double)count) to = voice->loop ? fmod(to, (double)count) : (double)count - 1;
    voice->frame = (uint64_t)to;
    return on;
}

// Moves voice on by a frame of the mix, step of its sound's frames, and gives the frame's gain: its fade, whose end
// ends a voice stopping, and its place, which ends one passing its sound's last frame without a loop.
static float move_frame(cog_audio_voice *voice, double step) {
    float gain = cog_audio_fade_next(&voice->fade);
    voice->ended = voice->stopping && cog_audio_fade_over(&voice->fade);
    if (!move_on(voice, step)) voice->ended = true;
    return gain;
}

uint32_t cog_audio_voice_read(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate) {
    if (voice->ended) return 0;
    if (voice->paused) {
        memset(out, 0, (size_t)frames * 2 * sizeof *out);
        return frames;
    }
    const cog_audio_sound *sound = voice->sound;
    const uint32_t channels = sound->channels;
    if (!sound->frame_count) {
        voice->ended = true;
        return 0;
    }
    const double step = step_at(voice, rate);
    float side_gains[2];
    cog_audio_voice_side_gains(voice, side_gains);
    uint32_t written = 0;
    while (written < frames && !voice->ended) {
        const float *at, *next;
        if (!frames_at(voice, &at, &next)) {
            // Its stream has not decoded them yet: silence, holding its place and its fade until it has, or its end if
            // it is stopping, since nothing is left to fade.
            if (voice->stopping) {
                voice->ended = true;
                return written;
            }
            memset(out + written * 2, 0, (size_t)(frames - written) * 2 * sizeof *out);
            return frames;
        }
        float sides[2];
        interpolate(at, next, (float)voice->between, channels, sides);
        if (channels == 1) sides[1] = sides[0];
        else if (voice->spatial) sides[0] = sides[1] = (sides[0] + sides[1]) / 2;
        // The frames are read, so the stream may decode over them as the voice moves on.
        float gain = move_frame(voice, step);
        for (uint32_t side = 0; side < 2; side++) out[written * 2 + side] = sides[side] * gain * side_gains[side];
        written++;
    }
    return written;
}

void cog_audio_voice_advance(cog_audio_voice *voice, uint64_t frames, uint32_t rate) {
    if (voice->stream) core_api->log(COG_LOG_FATAL, "audio: a voice with a stream moved on without rendering");
    if (voice->paused) return;
    if (!voice->sound->frame_count) {
        voice->ended = true;
        return;
    }
    const double step = step_at(voice, rate);
    for (uint64_t moved = 0; moved < frames && !voice->ended; moved++) move_frame(voice, step);
}

uint32_t cog_audio_voice_resample(cog_audio_voice *voice, float *out, uint32_t frames, uint32_t rate, bool *finished) {
    const uint32_t channels = voice->sound->channels;
    const double step = step_at(voice, rate);
    uint32_t written = 0;
    *finished = false;
    while (written < frames && !*finished) {
        const float *at, *next;
        if (!frames_at(voice, &at, &next)) break;
        interpolate(at, next, (float)voice->between, channels, out + written * channels);
        written++;
        *finished = !move_on(voice, step);
    }
    return written;
}
