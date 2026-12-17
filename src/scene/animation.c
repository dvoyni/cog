// Animations (api.md, scene; architecture.md, Scene, Time and animation): a resource holding a copy of its data and
// its duration in CPU memory, READY at its create, from any thread; and the animation attachment, which only stores
// what a node plays, from when, at what speed, and what it fades from. Scene never reads the data: each prepare packs
// the data of the animations its nodes play into group 0's animation_data, and the material's shader interprets it from
// the time into the animation, so nothing changes on the CPU while one plays. Since the data stays in CPU memory, a
// prepare after a device loss packs it again.
//
// An animation is freed on the main thread, at step 2 of the frame after its destroy, so a render reading it keeps it
// until the frame ends.
//
// A flipbook (architecture.md, Scene, Flipbooks) is an animation whose data is its frame table, cog_scene_flipbook's
// format, which cog:wgsl/sprite reads. Its create checks its frames and makes its end times at once; the rest of its
// table, each frame's page, UV, size and pivot, is filled once every frame is placed: at once, or by a settling queued
// for the main thread each frame until they are, which turns it READY, or FAILED for a frame that failed or frames of
// several atlases. Its settling holds it, as its resource does, each hold let go on the main thread.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "scene/scene.h"
#include "cog.h"

#include <inttypes.h>
#include <math.h>
#include <string.h>

// WebGPU's default largest storage binding, which every device accepts.
constexpr size_t largest_data = 128u << 20;

typedef struct animation {
    float duration;
    uint32_t size; // of data, in bytes
    // The main thread's: the pack it was last added to, and its place there, in u32s.
    uint64_t packed_in;
    uint32_t packed_at;
    // A flipbook's: its frame count, 0 for an animation of the game's own format, its handle, and, while its settling
    // runs, the frames it waits for.
    uint32_t frames;
    uint64_t handle;
    cog_gfx_sprite *waiting;
    uint32_t holds; // atomically: its resource's, and its settling's while it waits; let go on the main thread
    bool destroyed; // set by its type's destroy, from any thread
    alignas(16) unsigned char data[];
} animation;

static void let_go(animation *a) {
    if (!__atomic_sub_fetch(&a->holds, 1, __ATOMIC_ACQ_REL)) cog_free(a);
}

static void let_go_queued(void *data) {
    let_go(*(animation **)data);
}

static void destroy(void *object) {
    animation *a = object;
    __atomic_store_n(&a->destroyed, true, __ATOMIC_RELEASE);
    // A flipbook's frames bound the sprites playing it.
    cog_scene_bounds_changed();
    cog_loop_queue(let_go_queued, &a, sizeof a);
}

static const cog_resource_type animation_type = {.name = "animation", .destroy = destroy};

cog_animation cog_animation_create(cog_resource res, cog_bytes data, float duration) {
    static const char call[] = "cog_animation_create";
    if (!res.id) return (cog_animation){};
    if (!(duration > 0) || !isfinite(duration)) {
        cog_fail_at_call(call, "duration is %g, not a finite number above 0", (double)duration);
        return (cog_animation){};
    }
    if (data.size && !data.ptr) {
        cog_fail_at_call(call, "data.ptr is NULL with a size of %zu", data.size);
        return (cog_animation){};
    }
    if (data.size > largest_data) {
        cog_fail_at_call(call, "data.size is %zu, past the %zu bytes a storage binding holds", data.size,
                         largest_data);
        return (cog_animation){};
    }
    animation *a = cog_alloc_zero(sizeof *a + data.size);
    a->holds = 1;
    a->duration = duration;
    a->size = (uint32_t)data.size;
    if (data.size) memcpy(a->data, data.ptr, data.size);
    return (cog_animation){cog_resource_put(res, &animation_type, a, COG_RESOURCE_READY, call)};
}

cog_animation cog_animation_get(const char *id) {
    return (cog_animation){cog_resource_get(id, &animation_type, __func__, nullptr).id};
}

void cog_animation_destroy(cog_animation animation) {
    cog_resource_destroy(animation.id, &animation_type, __func__);
}

// animation's object while it is READY, NULL otherwise: silently for 0 and one still loading, failing call for a stale
// handle or one holding another type.
static animation *ready(cog_animation id, const char *call) {
    cog_resource_state state;
    animation *a = cog_resource_object(id.id, &animation_type, call, &state, nullptr);
    return state == COG_RESOURCE_READY ? a : nullptr;
}

// Flipbooks.

// a's frame table, after its head.
static cog_scene_flipbook_frame *table_of(const animation *a) {
    return (cog_scene_flipbook_frame *)(a->data + sizeof(cog_scene_flipbook));
}

// Fills frame from the placed sprite of info, keeping its end.
static void fill(cog_scene_flipbook_frame *frame, const cog_gfx_sprite_info *info) {
    frame->page = info->layer;
    frame->uv = info->uv;
    frame->size = (cog_vec2){(float)info->size.w, (float)info->size.h};
    frame->pivot = info->desc.pivot;
}

// How filling a flipbook's table from its frames went.
typedef enum filling {
    FILLED,  // every frame is placed, in one atlas
    WAITING, // a frame is not placed yet
    FAILED,  // frame failed
    MIXED,   // frame is of another atlas than first, the first placed
} filling;

// Fills the table of a from frames, its own: each frame placed so far, those placed checked to share an atlas, and
// gives how it went, the frame it stopped at in *frame and the first placed in *first. A frame that failed or is of
// another atlas stops it at once.
static filling fill_table(animation *a, const cog_gfx_sprite *frames, uint32_t *frame, uint32_t *first,
                          const char *call) {
    cog_gfx_atlas atlas = {};
    filling how = FILLED;
    for (uint32_t i = 0; i < a->frames; i++) {
        cog_resource_state state;
        cog_gfx_sprite_info info;
        *frame = i;
        if (!cog_gfx_sprite_placed(frames[i], call, &info, &state)) {
            if (state == COG_RESOURCE_FAILED) return FAILED;
            how = WAITING;
            continue;
        }
        if (!atlas.id) {
            atlas = info.atlas;
            *first = i;
        } else if (info.atlas.id != atlas.id) {
            return MIXED;
        }
        fill(&table_of(a)[i], &info);
    }
    return how;
}

// Fills a's table once every frame it waits for is placed, turning it READY, or FAILED for a frame that failed or
// frames of several atlases: true once it has, false while any frame is not placed yet.
static bool settle(animation *a) {
    uint32_t frame = 0, first = 0;
    switch (fill_table(a, a->waiting, &frame, &first, "cog_animation_create_flipbook")) {
    case WAITING: return false;
    case FILLED: cog_resource_ready(a->handle, a); return true;
    case FAILED: cog_resource_failed(a->handle, a, "frame %" PRIu32 " failed", frame); return true;
    case MIXED:
        cog_resource_failed(a->handle, a, "frames %" PRIu32 " and %" PRIu32 " are of different atlases", first, frame);
        return true;
    }
    return true;
}

// The queued settling: tries again at the next frame while a frame is not placed, then lets go of the frames and of
// its hold.
static void settle_queued(void *data) {
    animation *a = *(animation **)data;
    if (!__atomic_load_n(&a->destroyed, __ATOMIC_ACQUIRE) && !settle(a)) {
        cog_loop_queue(settle_queued, &a, sizeof a);
        return;
    }
    cog_scene_bounds_changed();
    cog_free(a->waiting);
    let_go(a);
}

// Whether the arguments of a flipbook's create describe one, failing call with why if not. A stale frame, or one
// holding another type, fails call by itself.
static bool flipbook_valid(const char *call, const cog_gfx_sprite *frames, uint32_t count, const float *durations,
                           float fps) {
    constexpr uint32_t most = (largest_data - sizeof(cog_scene_flipbook)) / sizeof(cog_scene_flipbook_frame);
    if (!frames || !count || count > most) {
        if (!frames)
            cog_fail_at_call(call, "frames is NULL");
        else if (!count)
            cog_fail_at_call(call, "count is 0");
        else
            cog_fail_at_call(call, "count is %" PRIu32 ", past the %" PRIu32 " frames a storage binding holds", count,
                             most);
        return false;
    }
    if (!durations && (!(fps > 0) || !isfinite(fps))) {
        cog_fail_at_call(call, "durations is NULL and fps is %g, not a finite number above 0", (double)fps);
        return false;
    }
    double sum = 0;
    for (uint32_t i = 0; durations && i < count; i++) {
        if (!(durations[i] > 0) || !isfinite(durations[i])) {
            cog_fail_at_call(call, "durations[%" PRIu32 "] is %g, not a finite number above 0", i,
                             (double)durations[i]);
            return false;
        }
        sum += durations[i];
    }
    if (!isfinite((float)(durations ? sum : count / (double)fps))) {
        cog_fail_at_call(call, "the frames' durations add up to more than a float holds");
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!frames[i].id) {
            cog_fail_at_call(call, "frames[%" PRIu32 "] is 0", i);
            return false;
        }
        cog_resource_state state;
        char why[cog_resource_why_size];
        cog_resource_object_why(frames[i].id, &cog_gfx_sprite_resource, call, &state, why);
        if (state == COG_RESOURCE_FAILED && !why[0]) return false;
    }
    return true;
}

cog_animation cog_animation_create_flipbook(cog_resource res, const cog_gfx_sprite *frames, uint32_t count,
                                            const float *durations, float fps) {
    static const char call[] = "cog_animation_create_flipbook";
    if (!res.id || !flipbook_valid(call, frames, count, durations, fps)) return (cog_animation){};
    uint32_t size = (uint32_t)(sizeof(cog_scene_flipbook) + count * sizeof(cog_scene_flipbook_frame));
    animation *a = cog_alloc_zero(sizeof *a + size);
    a->size = size;
    a->frames = count;
    a->handle = res.id;
    memcpy(a->data, &(cog_scene_flipbook){cog_scene_flipbook_mark, count}, sizeof(cog_scene_flipbook));
    // The end times, summed in a double, so uneven timings stay exact.
    double end = 0;
    for (uint32_t i = 0; i < count; i++) {
        end += durations ? durations[i] : 1.0 / fps;
        table_of(a)[i].end = (float)end;
    }
    a->duration = (float)end;
    // Frames placed already in several atlases fail the call; one that failed fails the flipbook, at its settling.
    uint32_t frame = 0, first = 0;
    filling how = fill_table(a, frames, &frame, &first, call);
    if (how == MIXED) {
        cog_free(a);
        cog_fail_at_call(call, "frames[%" PRIu32 "] and frames[%" PRIu32 "] are of different atlases", first, frame);
        return (cog_animation){};
    }
    if (how == FILLED) {
        a->holds = 1;
        return (cog_animation){cog_resource_put(res, &animation_type, a, COG_RESOURCE_READY, call)};
    }
    // Refused or dropped, a was destroyed, and the settling only lets go of it. Once queued, a may be gone.
    a->holds = 2;
    a->waiting = memcpy(cog_alloc(count * sizeof *frames), frames, count * sizeof *frames);
    uint64_t handle = cog_resource_put(res, &animation_type, a, COG_RESOURCE_PENDING, call);
    cog_loop_queue(settle_queued, &a, sizeof a);
    return (cog_animation){handle};
}

uint32_t cog_animation_get_flipbook_frame(cog_animation id, float time) {
    static const char call[] = "cog_animation_get_flipbook_frame";
    if (!id.id) return 0;
    const animation *a = ready(id, call);
    if (!a) return 0;
    if (!a->frames) {
        cog_fail_at_call(call, "animation 0x%016" PRIx64 " is no flipbook", id.id);
        return 0;
    }
    return cog_scene_flipbook_frame_at(table_of(a), a->frames, time);
}

// The attachment: the node's cog_animation_state, written through its scene's buffer.

// node's state, playing nothing at speed 1 where it has none, into *state; false if node cannot be used.
static bool state_of(cog_legacy_node node, cog_animation_state *state, const char *call) {
    if (!cog_scene_node_usable(node, call)) return false;
    const cog_animation_state *carried = cog_scene_node_read(node, COG_ANIMATION_STATE);
    *state = carried ? *carried : (cog_animation_state){.current.speed = 1};
    return true;
}

// node's scene's time, which its animations play by.
static double now(cog_legacy_node node) {
    return cog_scene_get_time(cog_legacy_node_get_scene(node));
}

// The seconds into playing at time, unwrapped.
static double into(const cog_animation_track *playing, double time) {
    return time * playing->speed - playing->start;
}

void cog_legacy_node_play_animation(cog_legacy_node node, cog_animation id, bool loop, float fade_seconds) {
    static const char call[] = "cog_legacy_node_play_animation";
    if (!id.id || !cog_scene_node_usable(node, call)) return;
    if (!(fade_seconds >= 0) || !isfinite(fade_seconds)) {
        cog_fail_at_call(call, "fade_seconds is %g, not a finite number of 0 or more", (double)fade_seconds);
        return;
    }
    // A managed animation still loading is played from now, and shaders see it once it is READY.
    char why[cog_resource_why_size];
    cog_resource_state state;
    cog_resource_object_why(id.id, &animation_type, call, &state, why);
    if (state == COG_RESOURCE_FAILED) {
        if (why[0]) cog_fail_at_call(call, "%s", why);
        return;
    }
    cog_animation_state record;
    state_of(node, &record, call);
    double time = now(node);
    bool fade = fade_seconds > 0 && record.current.animation.id;
    record.previous = fade ? record.current : (cog_animation_track){};
    record.fade_start = fade ? (float)time : 0;
    record.fade_length = fade ? fade_seconds : 0;
    float speed = record.current.speed;
    record.current = (cog_animation_track){id, (float)(time * speed), speed, loop};
    cog_scene_node_write(node, COG_ANIMATION_STATE, &record, call);
}

void cog_legacy_node_set_animation_speed(cog_legacy_node node, float speed) {
    static const char call[] = "cog_legacy_node_set_animation_speed";
    if (!cog_scene_node_usable(node, call)) return;
    if (!isfinite(speed)) {
        cog_fail_at_call(call, "speed is %g, not a finite number", (double)speed);
        return;
    }
    cog_animation_state record;
    state_of(node, &record, call);
    // The start moves so that the time into the animation is the same at the new speed.
    double time = now(node);
    record.current.start = (float)(time * speed - into(&record.current, time));
    record.current.speed = speed;
    cog_scene_node_write(node, COG_ANIMATION_STATE, &record, call);
}

void cog_legacy_node_stop_animation(cog_legacy_node node) {
    static const char call[] = "cog_legacy_node_stop_animation";
    if (!cog_scene_node_usable(node, call)) return;
    const cog_animation_state *record = cog_scene_node_read(node, COG_ANIMATION_STATE);
    if (record)
        cog_scene_node_write(node, COG_ANIMATION_STATE, &(cog_animation_state){.current.speed = record->current.speed},
                             call);
}

// The animation node plays, while it is READY, and its state in *record; NULL otherwise.
static const animation *playing_now(cog_legacy_node node, const cog_animation_state **record, const char *call) {
    *record = cog_scene_node_read(node, COG_ANIMATION_STATE);
    return *record && (*record)->current.animation.id ? ready((*record)->current.animation, call) : nullptr;
}

const cog_scene_flipbook_frame *cog_scene_node_flipbook(cog_legacy_node node, uint32_t *count, const char *call) {
    const cog_animation_state *record;
    const animation *a = playing_now(node, &record, call);
    *count = a ? a->frames : 0;
    return *count ? table_of(a) : nullptr;
}

// The seconds into playing at time, wrapped at its duration when it loops, held between 0 and it otherwise, as
// cog:wgsl/scene's cog_animation_time gives it.
static double wrapped(const cog_animation_track *playing, double time, float duration) {
    double t = into(playing, time);
    if (!playing->loop) return t < 0 ? 0 : t > duration ? duration : t;
    return t - duration * floor(t / duration);
}

float cog_legacy_node_get_animation_time(cog_legacy_node node) {
    static const char call[] = "cog_legacy_node_get_animation_time";
    if (!cog_scene_node_usable(node, call)) return 0;
    const cog_animation_state *record;
    const animation *a = playing_now(node, &record, call);
    return a ? (float)wrapped(&record->current, now(node), a->duration) : 0;
}

// Packing.

// playing's CogNodeAnimation, its animation's data added to data if data's pack has not seen it.
static cog_scene_gpu_animation pack(const cog_animation_track *playing, cog_scene_animation_data *data,
                                    const char *call) {
    animation *a = playing->animation.id ? ready(playing->animation, call) : nullptr;
    if (!a) return (cog_scene_gpu_animation){};
    if (a->packed_in != data->pack) {
        uint32_t padded = (a->size + 3) / 4 * 4, end = data->size + padded;
        if (end > data->capacity) {
            data->capacity = end > 2 * data->capacity ? end : 2 * data->capacity;
            data->bytes = cog_realloc(data->bytes, data->capacity);
        }
        memcpy(data->bytes + data->size, a->data, a->size);
        memset(data->bytes + data->size + a->size, 0, padded - a->size);
        a->packed_in = data->pack;
        a->packed_at = data->size / 4;
        data->size += padded;
    }
    return (cog_scene_gpu_animation){
        .data_offset = a->packed_at,
        .start = playing->start,
        .speed = playing->speed,
        .duration = a->duration,
        .looping = playing->loop,
    };
}

cog_scene_gpu_animations cog_scene_node_animations(cog_legacy_node node, cog_scene_animation_data *data, const char *call) {
    const cog_animation_state *record = cog_scene_node_read(node, COG_ANIMATION_STATE);
    if (!record) return (cog_scene_gpu_animations){};
    cog_scene_gpu_animations gpu = {pack(&record->current, data, call), pack(&record->previous, data, call)};
    // With nothing to fade from, the animation shows alone.
    if (gpu.previous.duration > 0) {
        gpu.fade_start = record->fade_start;
        gpu.fade_length = record->fade_length;
    }
    return gpu;
}
