// Animations (api.md, scene; architecture.md, Scene, Time and animation): a resource holding a copy of its data and
// its duration in CPU memory, READY at its create, from any thread; and the calls on entities, which only store in an
// entity's cog_animation_state what it plays, from when, at what speed, and what it fades from. Scene never reads the
// data: each scene update packs the data of the animations its entities play, each once, which the frame's first draw
// uploads as group 0's animation_data, and the material's shader interprets it from the time into the animation, so
// nothing changes on the CPU while one plays. Since the data stays in CPU memory, a draw after a device loss uploads
// it again.
//
// An animation is freed on the main thread, at step 2 of the frame after its destroy, so a render reading it keeps it
// until the frame ends.
//
// A flipbook (architecture.md, Scene, Flipbooks) is an animation whose data is its frame table, scene_flipbook's
// format, which cog:wgsl/sprite reads. Its create checks its frames and makes its end times at once; the rest of its
// table, each frame's page, UV, size and pivot, is filled once every frame is placed: at once, or by a settling queued
// for the main thread each frame until they are, which turns it READY, or FAILED for a frame that failed or frames of
// several atlases. Its settling holds it, as its resource does, each hold let go on the main thread.

#include "gfx/api.h"
#include "platform/api.h"
#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// WebGPU's default largest storage binding, which every device accepts.
constexpr size_t largest_data = 128u << 20;

typedef struct animation {
    float duration;
    uint32_t size; // of data, in bytes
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
    if (!__atomic_sub_fetch(&a->holds, 1, __ATOMIC_ACQ_REL)) core_api->free(a);
}

static void let_go_queued(void *data) {
    let_go(*(animation **)data);
}

static void destroy(void *object) {
    animation *a = object;
    __atomic_store_n(&a->destroyed, true, __ATOMIC_RELEASE);
    // A flipbook's frames bound the sprites playing it.
    scene_bounds_changed();
    platform_api->loop_queue(let_go_queued, &a, sizeof a);
}

static const cog_resource_type animation_type = {.name = "animation", .destroy = destroy};

cog_animation scene_animation_create(cog_resource res, cog_bytes data, float duration) {
    static const char call[] = "scene_api->animation_create";
    if (!res.id) return (cog_animation){};
    if (!(duration > 0) || !isfinite(duration)) {
        core_api->fail_at_call(call, "duration is %g, not a finite number above 0", (double)duration);
        return (cog_animation){};
    }
    if (data.size && !data.ptr) {
        core_api->fail_at_call(call, "data.ptr is NULL with a size of %zu", data.size);
        return (cog_animation){};
    }
    if (data.size > largest_data) {
        core_api->fail_at_call(call, "data.size is %zu, past the %zu bytes a storage binding holds", data.size,
                         largest_data);
        return (cog_animation){};
    }
    animation *a = core_api->alloc_zero(sizeof *a + data.size);
    a->holds = 1;
    a->duration = duration;
    a->size = (uint32_t)data.size;
    if (data.size) memcpy(a->data, data.ptr, data.size);
    return (cog_animation){core_api->resource_put(res, &animation_type, a, COG_RESOURCE_READY, call)};
}

cog_animation scene_animation_get(const char *id) {
    return (cog_animation){core_api->resource_get(id, &animation_type, "scene_api->animation_get", nullptr).id};
}

void scene_animation_destroy(cog_animation animation) {
    core_api->resource_destroy(animation.id, &animation_type, "scene_api->animation_destroy");
}

// animation's object while it is READY, NULL otherwise: silently for 0 and one still loading, failing call for a stale
// handle or one holding another type.
static animation *ready(cog_animation id, const char *call) {
    cog_resource_state state;
    animation *a = core_api->resource_object(id.id, &animation_type, call, &state, nullptr);
    return state == COG_RESOURCE_READY ? a : nullptr;
}

// Flipbooks.

// a's frame table, after its head.
static scene_flipbook_frame *table_of(const animation *a) {
    return (scene_flipbook_frame *)(a->data + sizeof(scene_flipbook));
}

// Fills frame from the placed sprite of info, keeping its end.
static void fill(scene_flipbook_frame *frame, const cog_gfx_sprite_info *info) {
    frame->page = info->layer;
    frame->uv = info->uv;
    frame->pivot = info->desc.pivot;
    frame->design_size[0] = (uint16_t)info->design_size.w;
    frame->design_size[1] = (uint16_t)info->design_size.h;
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
        if (!scene_sprite_get_placement(frames[i], call, &info, &state)) {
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
    switch (fill_table(a, a->waiting, &frame, &first, "scene_api->animation_create_flipbook")) {
    case WAITING: return false;
    case FILLED: core_api->resource_ready(a->handle, a); return true;
    case FAILED: core_api->resource_failed(a->handle, a, "frame %" PRIu32 " failed", frame); return true;
    case MIXED:
        core_api->resource_failed(a->handle, a, "frames %" PRIu32 " and %" PRIu32 " are of different atlases", first, frame);
        return true;
    }
    return true;
}

// The queued settling: tries again at the next frame while a frame is not placed, then lets go of the frames and of
// its hold.
static void settle_queued(void *data) {
    animation *a = *(animation **)data;
    if (!__atomic_load_n(&a->destroyed, __ATOMIC_ACQUIRE) && !settle(a)) {
        platform_api->loop_queue(settle_queued, &a, sizeof a);
        return;
    }
    scene_bounds_changed();
    core_api->free(a->waiting);
    let_go(a);
}

// Whether the arguments of a flipbook's create describe one, failing call with why if not. A stale frame, or one
// holding another type, fails call by itself.
static bool flipbook_valid(const char *call, const cog_gfx_sprite *frames, uint32_t count, const float *durations,
                           float fps) {
    constexpr uint32_t most = (largest_data - sizeof(scene_flipbook)) / sizeof(scene_flipbook_frame);
    if (!frames || !count || count > most) {
        if (!frames)
            core_api->fail_at_call(call, "frames is NULL");
        else if (!count)
            core_api->fail_at_call(call, "count is 0");
        else
            core_api->fail_at_call(call, "count is %" PRIu32 ", past the %" PRIu32 " frames a storage binding holds", count,
                             most);
        return false;
    }
    if (!durations && (!(fps > 0) || !isfinite(fps))) {
        core_api->fail_at_call(call, "durations is NULL and fps is %g, not a finite number above 0", (double)fps);
        return false;
    }
    double sum = 0;
    for (uint32_t i = 0; durations && i < count; i++) {
        if (!(durations[i] > 0) || !isfinite(durations[i])) {
            core_api->fail_at_call(call, "durations[%" PRIu32 "] is %g, not a finite number above 0", i,
                             (double)durations[i]);
            return false;
        }
        sum += durations[i];
    }
    if (!isfinite((float)(durations ? sum : count / (double)fps))) {
        core_api->fail_at_call(call, "the frames' durations add up to more than a float holds");
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        if (!frames[i].id) {
            core_api->fail_at_call(call, "frames[%" PRIu32 "] is 0", i);
            return false;
        }
        cog_resource_state state;
        char why[COG_RESOURCE_WHY_SIZE];
        core_api->resource_object_why(frames[i].id, gfx_resource_type_get(COG_GFX_RESOURCE_SPRITE), call, &state, why);
        if (state == COG_RESOURCE_FAILED && !why[0]) return false;
    }
    return true;
}

cog_animation scene_animation_create_flipbook(cog_resource res, const cog_gfx_sprite *frames, uint32_t count,
                                            const float *durations, float fps) {
    static const char call[] = "scene_api->animation_create_flipbook";
    if (!res.id || !flipbook_valid(call, frames, count, durations, fps)) return (cog_animation){};
    uint32_t size = (uint32_t)(sizeof(scene_flipbook) + count * sizeof(scene_flipbook_frame));
    animation *a = core_api->alloc_zero(sizeof *a + size);
    a->size = size;
    a->frames = count;
    a->handle = res.id;
    memcpy(a->data, &(scene_flipbook){scene_flipbook_mark, count}, sizeof(scene_flipbook));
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
        core_api->free(a);
        core_api->fail_at_call(call, "frames[%" PRIu32 "] and frames[%" PRIu32 "] are of different atlases", first, frame);
        return (cog_animation){};
    }
    if (how == FILLED) {
        a->holds = 1;
        return (cog_animation){core_api->resource_put(res, &animation_type, a, COG_RESOURCE_READY, call)};
    }
    // Refused or dropped, a was destroyed, and the settling only lets go of it. Once queued, a may be gone.
    a->holds = 2;
    a->waiting = memcpy(core_api->alloc(count * sizeof *frames), frames, count * sizeof *frames);
    uint64_t handle = core_api->resource_put(res, &animation_type, a, COG_RESOURCE_PENDING, call);
    platform_api->loop_queue(settle_queued, &a, sizeof a);
    return (cog_animation){handle};
}

uint32_t scene_animation_get_flipbook_frame(cog_animation id, float time) {
    static const char call[] = "scene_api->animation_get_flipbook_frame";
    if (!id.id) return 0;
    const animation *a = ready(id, call);
    if (!a) return 0;
    if (!a->frames) {
        core_api->fail_at_call(call, "animation 0x%016" PRIx64 " is no flipbook", id.id);
        return 0;
    }
    return scene_flipbook_frame_at(table_of(a), a->frames, time);
}

// What an entity plays: its cog_animation_state, written through its scene's buffer.

// entity's state in *state, where it has none playing nothing at speed 1, spawned as ecs will fill it once added, and
// in *carried, its component, NULL for none: false if scene or entity cannot be used.
static bool state_of(cog_scene scene, cog_entity entity, cog_animation_state *state,
                     const cog_animation_state **carried, const char *call) {
    const void *value;
    if (!scene_entity_get(scene, entity, scene_components.animation_state, &value, call)) return false;
    *carried = value;
    *state = value ? *(const cog_animation_state *)value
                   : (cog_animation_state){
                         .current.speed = 1,
                         .spawned = (float)ecs_api->world_get_time(scene_get_world(scene, call)),
                     };
    return true;
}

// The seconds on scene's clock since state came onto its entity, which its starts and fades count from.
static double state_get_age(cog_scene scene, const cog_animation_state *state) {
    return scene_get_time(scene) - state->spawned;
}

// The seconds into playing at time since it spawned, unwrapped.
static double into(const cog_animation_track *playing, double time) {
    return time * playing->speed - playing->start;
}

static void play(cog_scene scene, cog_entity entity, cog_animation id, bool loop, float fade_seconds,
                 const char *call) {
    cog_animation_state record;
    const cog_animation_state *carried;
    if (!id.id || !state_of(scene, entity, &record, &carried, call)) return;
    if (!(fade_seconds >= 0) || !isfinite(fade_seconds)) {
        core_api->fail_at_call(call, "fade_seconds is %g, not a finite number of 0 or more", (double)fade_seconds);
        return;
    }
    // A managed animation still loading is played from now, and shaders see it once it is READY.
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    core_api->resource_object_why(id.id, &animation_type, call, &state, why);
    if (state == COG_RESOURCE_FAILED) {
        if (why[0]) core_api->fail_at_call(call, "%s", why);
        return;
    }
    double time = state_get_age(scene, &record);
    bool fade = fade_seconds > 0 && record.current.animation.id;
    record.previous = fade ? record.current : (cog_animation_track){};
    record.fade_start = fade ? (float)time : 0;
    record.fade_length = fade ? fade_seconds : 0;
    float speed = record.current.speed;
    record.current = (cog_animation_track){id, (float)(time * speed), speed, loop};
    scene_entity_put(scene, entity, scene_components.animation_state, &record);
}

static void set_speed(cog_scene scene, cog_entity entity, float speed, const char *call) {
    cog_animation_state record;
    const cog_animation_state *carried;
    if (!state_of(scene, entity, &record, &carried, call)) return;
    if (!isfinite(speed)) {
        core_api->fail_at_call(call, "speed is %g, not a finite number", (double)speed);
        return;
    }
    // The start moves so that the time into the animation is the same at the new speed.
    double time = state_get_age(scene, &record);
    record.current.start = (float)(time * speed - into(&record.current, time));
    record.current.speed = speed;
    scene_entity_put(scene, entity, scene_components.animation_state, &record);
}

static void stop(cog_scene scene, cog_entity entity, const char *call) {
    cog_animation_state record;
    const cog_animation_state *carried;
    if (state_of(scene, entity, &record, &carried, call) && carried)
        scene_entity_put(scene, entity, scene_components.animation_state,
                         &(cog_animation_state){.current.speed = record.current.speed, .spawned = record.spawned});
}

const scene_flipbook_frame *scene_flipbook_of(const cog_animation_state *playing, uint32_t *count,
                                              const char *call) {
    const animation *a = playing->current.animation.id ? ready(playing->current.animation, call) : nullptr;
    *count = a ? a->frames : 0;
    return *count ? table_of(a) : nullptr;
}

// The seconds into playing at time since it spawned, wrapped at its duration when it loops, held between 0 and it
// otherwise, as cog:wgsl/scene's cog_animation_time gives it.
static double wrapped(const cog_animation_track *playing, double time, float duration) {
    double t = into(playing, time);
    if (!playing->loop) return t < 0 ? 0 : t > duration ? duration : t;
    return t - duration * floor(t / duration);
}

static float time_of(cog_scene scene, cog_entity entity, const char *call) {
    cog_animation_state record;
    const cog_animation_state *carried;
    if (!state_of(scene, entity, &record, &carried, call)) return 0;
    const animation *a = record.current.animation.id ? ready(record.current.animation, call) : nullptr;
    return a ? (float)wrapped(&record.current, state_get_age(scene, &record), a->duration) : 0;
}

void scene_animation_play(cog_scene scene, cog_entity entity, cog_animation animation, bool loop, float fade_seconds) {
    play(scene, entity, animation, loop, fade_seconds, "scene_api->animation_play");
}

void scene_animation_set_speed(cog_scene scene, cog_entity entity, float speed) {
    set_speed(scene, entity, speed, "scene_api->animation_set_speed");
}

void scene_animation_stop(cog_scene scene, cog_entity entity) {
    stop(scene, entity, "scene_api->animation_stop");
}

float scene_animation_get_time(cog_scene scene, cog_entity entity) {
    return time_of(scene, entity, "scene_api->animation_get_time");
}

// Packing.

static int by_id(const void *left, const void *right) {
    uint64_t first = ((const scene_packed_animation *)left)->id;
    uint64_t second = ((const scene_packed_animation *)right)->id;
    return (first > second) - (first < second);
}

// Lists playing's animation in data, while it is READY.
static void list_track(const cog_animation_track *playing, scene_animation_data *data, const char *call) {
    if (!playing->animation.id || !ready(playing->animation, call)) return;
    if (data->count == data->packed_capacity) {
        data->packed_capacity = data->packed_capacity ? data->packed_capacity * 2 : 16;
        data->packed = core_api->realloc(data->packed, data->packed_capacity * sizeof *data->packed);
    }
    data->packed[data->count++] = (scene_packed_animation){playing->animation.id};
}

void scene_animations_pack(scene_animation_data *data, cog_query query, const char *call) {
    data->size = data->count = 0;
    uint32_t count;
    const cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t i = 0; i < count; i++) {
        const cog_animation_state *states = cog_chunk_column(&chunks[i], 0);
        for (uint32_t row = 0; row < chunks[i].count; row++) {
            list_track(&states[row].current, data, call);
            list_track(&states[row].previous, data, call);
        }
    }
    if (!data->count) return;
    // Sorted, each once, then their data, each padded to whole u32s.
    qsort(data->packed, data->count, sizeof *data->packed, by_id);
    uint32_t unique = 0;
    for (uint32_t i = 0; i < data->count; i++)
        if (!unique || data->packed[i].id != data->packed[unique - 1].id) data->packed[unique++] = data->packed[i];
    data->count = unique;
    for (uint32_t i = 0; i < unique; i++) {
        const animation *a = ready((cog_animation){data->packed[i].id}, call);
        uint32_t padded = (a->size + 3) / 4 * 4, end = data->size + padded;
        if (end > data->capacity) {
            data->capacity = end > 2 * data->capacity ? end : 2 * data->capacity;
            data->bytes = core_api->realloc(data->bytes, data->capacity);
        }
        memcpy(data->bytes + data->size, a->data, a->size);
        memset(data->bytes + data->size + a->size, 0, padded - a->size);
        data->packed[i].at = data->size / 4;
        data->size += padded;
    }
}

void scene_animation_data_free(scene_animation_data *data) {
    core_api->free(data->bytes);
    core_api->free(data->packed);
}

// playing's CogAnimation, of a state that spawned then, at the offset data's pack gave its animation: none where it
// left it out.
static scene_gpu_animation gpu_of(const cog_animation_track *playing, float spawned, const scene_animation_data *data,
                                  const char *call) {
    const animation *a = playing->animation.id ? ready(playing->animation, call) : nullptr;
    const scene_packed_animation key = {playing->animation.id}, *packed =
        a && data->count ? bsearch(&key, data->packed, data->count, sizeof *data->packed, by_id) : nullptr;
    if (!packed) return (scene_gpu_animation){};
    return (scene_gpu_animation){
        .data_offset = packed->at,
        .start = (float)((double)spawned * playing->speed + playing->start), // shaders count from the clock's 0
        .speed = playing->speed,
        .duration = a->duration,
        .looping = playing->loop,
    };
}

scene_gpu_animations scene_animations_of(const cog_animation_state *record,
                                         const scene_animation_data *data, const char *call) {
    scene_gpu_animations gpu = {gpu_of(&record->current, record->spawned, data, call),
                                gpu_of(&record->previous, record->spawned, data, call)};
    // With nothing to fade from, the animation shows alone.
    if (gpu.previous.duration > 0) {
        gpu.fade_start = record->spawned + record->fade_start;
        gpu.fade_length = record->fade_length;
    }
    return gpu;
}
