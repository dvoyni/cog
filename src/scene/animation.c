// Animations (api.md, scene; architecture.md, Scene, Time and animation): a resource holding a copy of its data and
// its duration in CPU memory, READY at its create, from any thread; and the animation attachment, which only stores
// what a node plays, from when, at what speed, and what it fades from. Scene never reads the data: each prepare packs
// the data of the animations its nodes play into group 0's animation_data, and the material's shader interprets it from
// the time into the animation, so nothing changes on the CPU while one plays. Since the data stays in CPU memory, a
// prepare after a device loss packs it again.
//
// An animation is freed on the main thread, at step 2 of the frame after its destroy, so a render reading it keeps it
// until the frame ends.

#include "core/core.h"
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
    unsigned char data[];
} animation;

static void free_queued(void *data) {
    cog_free(*(animation **)data);
}

static void destroy(void *object) {
    cog_loop_queue(free_queued, &object, sizeof object);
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

// The attachment.

// node's record, made playing nothing at speed 1 if it had none; NULL if node cannot be used.
static cog_scene_animations *record_of(cog_node node, const char *call) {
    if (!cog_scene_node_usable(node, call)) return nullptr;
    cog_scene_animations *record = cog_scene_get_record(node, COG_SCENE_ANIMATION, call);
    if (record) return record;
    record = cog_scene_attach(node, COG_SCENE_ANIMATION, call);
    record->current.speed = 1;
    return record;
}

// node's scene's time, which its animations play by.
static double now(cog_node node) {
    return cog_scene_get_time(cog_node_get_scene(node));
}

// The seconds into playing at time, unwrapped.
static double into(const cog_scene_playing *playing, double time) {
    return time * playing->speed - playing->start;
}

void cog_node_play_animation(cog_node node, cog_animation id, bool loop, float fade_seconds) {
    static const char call[] = "cog_node_play_animation";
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
    cog_scene_animations *record = record_of(node, call);
    double time = now(node);
    bool fade = fade_seconds > 0 && record->current.animation.id;
    record->previous = fade ? record->current : (cog_scene_playing){};
    record->fade_start = fade ? time : 0;
    record->fade_length = fade ? fade_seconds : 0;
    float speed = record->current.speed;
    record->current = (cog_scene_playing){id, time * speed, speed, loop};
}

void cog_node_set_animation_speed(cog_node node, float speed) {
    static const char call[] = "cog_node_set_animation_speed";
    if (!cog_scene_node_usable(node, call)) return;
    if (!isfinite(speed)) {
        cog_fail_at_call(call, "speed is %g, not a finite number", (double)speed);
        return;
    }
    cog_scene_animations *record = record_of(node, call);
    // The start moves so that the time into the animation is the same at the new speed.
    double time = now(node);
    record->current.start = time * speed - into(&record->current, time);
    record->current.speed = speed;
}

void cog_node_stop_animation(cog_node node) {
    static const char call[] = "cog_node_stop_animation";
    if (!cog_scene_node_usable(node, call)) return;
    cog_scene_animations *record = cog_scene_get_record(node, COG_SCENE_ANIMATION, call);
    if (record) *record = (cog_scene_animations){.current.speed = record->current.speed};
}

// The seconds into playing at time, wrapped at its duration when it loops, held between 0 and it otherwise, as
// cog:wgsl/scene's cog_animation_time gives it.
static double wrapped(const cog_scene_playing *playing, double time, float duration) {
    double t = into(playing, time);
    if (!playing->loop) return t < 0 ? 0 : t > duration ? duration : t;
    return t - duration * floor(t / duration);
}

float cog_node_get_animation_time(cog_node node) {
    static const char call[] = "cog_node_get_animation_time";
    if (!cog_scene_node_usable(node, call)) return 0;
    const cog_scene_animations *record = cog_scene_get_record(node, COG_SCENE_ANIMATION, call);
    const animation *a = record && record->current.animation.id ? ready(record->current.animation, call) : nullptr;
    return a ? (float)wrapped(&record->current, now(node), a->duration) : 0;
}

// Packing.

// playing's CogNodeAnimation, its animation's data added to data if data's pack has not seen it.
static cog_scene_gpu_animation pack(const cog_scene_playing *playing, cog_scene_animation_data *data,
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
        .start = (float)playing->start,
        .speed = playing->speed,
        .duration = a->duration,
        .looping = playing->loop,
    };
}

cog_scene_gpu_animations cog_scene_node_animations(cog_node node, cog_scene_animation_data *data, const char *call) {
    const cog_scene_animations *record = cog_scene_get_record(node, COG_SCENE_ANIMATION, call);
    if (!record) return (cog_scene_gpu_animations){};
    cog_scene_gpu_animations gpu = {pack(&record->current, data, call), pack(&record->previous, data, call)};
    // With nothing to fade from, the animation shows alone.
    if (gpu.previous.duration > 0) {
        gpu.fade_start = (float)record->fade_start;
        gpu.fade_length = record->fade_length;
    }
    return gpu;
}
