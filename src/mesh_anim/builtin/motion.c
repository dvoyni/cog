// Motions (architecture.md, Skeletal animation, Motions): a resource holding keys for some joints of one skeleton and
// for some morph targets, in the CPU's memory alone, made from any thread, READY once its skeleton is.
//
// A motion keeps its keys as they were given, but for turns, which take 8 bytes each. A track that never changes is
// left out where it is the rest pose, and kept as one key where it is not, and tracks whose keys stand at the same
// times, as an exporter's do, share those times. The joints of the turns left out are kept, since on another skeleton,
// whose rest pose may be another, they turn as here. A target's track is never left out, since what the target shows by
// itself is each mesh's.
//
// While its skeleton loads, a motion keeps a copy of its desc and asks again at each frame. It is freed on the main
// thread, at step 2 of a frame after its destroy, so whoever reads it keeps it until the frame ends.

#include "mesh_anim/builtin/mesh_anim.h"
#include "platform/api.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- what a motion holds

// A rotation's four numbers, each from -1 to 1 as a whole number from -turn_scale to turn_scale.
typedef struct packed_turn {
    int16_t numbers[4]; // x, y, z and w
} packed_turn;

constexpr float turn_scale = 32767;

// When some tracks' keys stand, from the motion's first key on.
typedef struct key_times {
    uint32_t count;
    const float *seconds;
} key_times;

// Which keys are a track's.
typedef struct track_keys {
    uint32_t times; // which of the motion's key times
    uint32_t first; // in turns, in vectors or in weights, by what the track moves
    bool is_stepped;
} track_keys;

typedef struct track {
    uint32_t joint;
    uint32_t kind; // a cog_motion_track_kind, not COG_MOTION_TRACK_MORPH
    track_keys keys;
} track;

// The keys of a morph target's weight.
typedef struct morph_track {
    const char *target; // core_api->string_keep's
    track_keys keys;
} morph_track;

struct mesh_anim_motion {
    cog_skeleton skeleton;
    float length;
    uint32_t track_count, morph_track_count, times_count, resting_count;
    bool is_of_joints; // it was given tracks of joints, whatever of them is left out
    const track *tracks;
    const morph_track *morph_tracks;
    const uint32_t *resting; // the joints of the turns left out
    const key_times *times; // the first is one key's, for the tracks that never change
    const packed_turn *turns;
    const cog_vec3 *vectors;
    const float *weights;
};

// ---- a motion read

// Where a time stands among keys: at one, and how far from it to the next.
typedef struct key_place {
    uint32_t key;
    float way; // 0 at the last
} key_place;

// Where time stands from key on, the last of times at or before it or the first.
static key_place get_key_place(const key_times *times, uint32_t key, float time) {
    const float *at = &times->seconds[key];
    return (key_place){key, key + 1 < times->count && time > at[0] ? (time - at[0]) / (at[1] - at[0]) : 0};
}

static key_place find_key(const key_times *times, float time) {
    uint32_t key = 0, end = times->count;
    while (end - key > 1) {
        const uint32_t middle = key + (end - key) / 2;
        if (times->seconds[middle] <= time) key = middle;
        else end = middle;
    }
    return get_key_place(times, key, time);
}

static cog_quat unpack_turn(const packed_turn *turn) {
    const int16_t *numbers = turn->numbers;
    return (cog_quat){numbers[0] / turn_scale, numbers[1] / turn_scale, numbers[2] / turn_scale,
                      numbers[3] / turn_scale};
}

float mesh_anim_get_motion_length(const mesh_anim_motion *motion) {
    return motion->length;
}

cog_skeleton mesh_anim_get_motion_skeleton(const mesh_anim_motion *motion) {
    return motion->skeleton;
}

static void put_turn(mesh_anim_places *places, uint32_t joint, cog_quat turn) {
    mesh_anim_vector *rotation = places[joint / 4].rotation;
    const uint32_t lane = joint % 4;
    rotation[0][lane] = turn.x;
    rotation[1][lane] = turn.y;
    rotation[2][lane] = turn.z;
    rotation[3][lane] = turn.w;
}

// Turns the joints that motion leaves at rest as they stand in the skeleton it was made for.
static void put_resting_turns(const mesh_anim_motion *motion, const mesh_anim_match *match,
                              mesh_anim_places *places) {
    for (uint32_t i = 0; i < motion->resting_count; i++) {
        const uint32_t source = motion->resting[i], joint = match->joints[source];
        if (joint == mesh_anim_no_joint) continue;
        put_turn(places, joint, mesh_anim_get_place(match->source->rest.places, source).rotation);
    }
}

// A place or a scale that a motion gives a joint, as the one of a joint of those proportions.
static cog_vec3 fit_vector(const mesh_anim_proportion *proportion, cog_motion_track_kind kind, cog_vec3 given) {
    if (kind == COG_MOTION_TRACK_SCALE)
        return (cog_vec3){given.x * proportion->scale.x, given.y * proportion->scale.y, given.z * proportion->scale.z};
    return cog_vec3_add(cog_vec3_scale(given, proportion->move), proportion->offset);
}

// Puts motion's tracks on places, each at its key among found, by its key times. It is compiled once for a motion on
// its own skeleton, where match is NULL, and once for one on another, so that the first pays nothing for the second.
[[gnu::always_inline]] static inline void put_tracks(const mesh_anim_motion *motion, const key_place *found,
                                                     const mesh_anim_match *match, mesh_anim_places *places) {
    for (uint32_t i = 0; i < motion->track_count; i++) {
        const track *moved = &motion->tracks[i];
        const uint32_t joint = match ? match->joints[moved->joint] : moved->joint;
        if (match && joint == mesh_anim_no_joint) continue;
        const uint32_t key = moved->keys.first + found[moved->keys.times].key;
        const float way = moved->keys.is_stepped ? 0 : found[moved->keys.times].way;
        if (moved->kind == COG_MOTION_TRACK_TURN) {
            const cog_quat from = unpack_turn(&motion->turns[key]);
            put_turn(places, joint, way > 0 ? cog_quat_slerp(from, unpack_turn(&motion->turns[key + 1]), way)
                                            : mesh_anim_make_unit(from));
            continue;
        }
        cog_vec3 vector = motion->vectors[key];
        if (way > 0) vector = cog_vec3_lerp(vector, motion->vectors[key + 1], way);
        if (match) vector = fit_vector(&match->proportions[moved->joint], moved->kind, vector);
        mesh_anim_places *group = &places[joint / 4];
        const uint32_t lane = joint % 4;
        mesh_anim_vector *to = moved->kind == COG_MOTION_TRACK_MOVE ? group->position : group->scale;
        to[0][lane] = vector.x;
        to[1][lane] = vector.y;
        to[2][lane] = vector.z;
    }
}

void mesh_anim_read_places(const mesh_anim_motion *motion, float time, const mesh_anim_match *match,
                           mesh_anim_places *places) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    key_place *found = COG_ARENA_ALLOC_ARRAY(arena, key_place, motion->times_count);
    for (uint32_t i = 0; i < motion->times_count; i++) found[i] = find_key(&motion->times[i], time);
    if (match) {
        put_resting_turns(motion, match, places);
        put_tracks(motion, found, match, places);
    } else {
        put_tracks(motion, found, nullptr, places);
    }
    core_api->arena_reset_to(arena, mark);
}

// ---- a motion's morph targets read

uint32_t mesh_anim_count_morph_tracks(const mesh_anim_motion *motion) {
    return motion->morph_track_count;
}

bool mesh_anim_is_morphs_alone(const mesh_anim_motion *motion) {
    return !motion->is_of_joints;
}

const char *mesh_anim_get_track_target(const mesh_anim_motion *motion, uint32_t track) {
    return motion->morph_tracks[track].target;
}

// The weight of a track of those keys where its key times stand at place.
static float read_weight(const mesh_anim_motion *motion, const track_keys *keys, key_place place) {
    const float *weight = &motion->weights[keys->first + place.key];
    return place.way > 0 && !keys->is_stepped ? cog_lerp(weight[0], weight[1], place.way) : weight[0];
}

float mesh_anim_read_track_weight(const mesh_anim_motion *motion, uint32_t track, float time) {
    const track_keys *keys = &motion->morph_tracks[track].keys;
    return read_weight(motion, keys, find_key(&motion->times[keys->times], time));
}

// How far a walk through a motion's keys has come in some of its key times.
typedef struct key_walk {
    uint32_t times;
    uint32_t passed_count;
} key_walk;

// Fills weights with those of count of motion's tracks of targets at time, from the keys that walks have passed on.
static void read_weights(const mesh_anim_motion *motion, const uint32_t *tracks, uint32_t count,
                         const key_walk *walks, uint32_t walk_count, float time, key_place *places, float *weights) {
    for (uint32_t i = 0; i < walk_count; i++) {
        const uint32_t passed_count = walks[i].passed_count;
        places[walks[i].times] =
            get_key_place(&motion->times[walks[i].times], passed_count ? passed_count - 1 : 0, time);
    }
    for (uint32_t i = 0; i < count; i++) {
        const track_keys *keys = &motion->morph_tracks[tracks[i]].keys;
        weights[i] = read_weight(motion, keys, places[keys->times]);
    }
}

void mesh_anim_visit_morph_keys(const mesh_anim_motion *motion, const uint32_t *tracks, uint32_t count,
                                void (*visit)(void *payload, const float *weights), void *payload) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    key_place *places = COG_ARENA_ALLOC_ARRAY(arena, key_place, motion->times_count);
    float *weights = COG_ARENA_ALLOC_ARRAY(arena, float, count);
    key_walk *walks = COG_ARENA_ALLOC_ARRAY(arena, key_walk, count);
    uint32_t walk_count = 0;
    bool is_any_stepped = false;
    for (uint32_t i = 0; i < count; i++) {
        const track_keys *keys = &motion->morph_tracks[tracks[i]].keys;
        is_any_stepped |= keys->is_stepped;
        uint32_t known = 0;
        while (known < walk_count && walks[known].times != keys->times) known++;
        if (known == walk_count) walks[walk_count++] = (key_walk){.times = keys->times};
    }
    for (;;) {
        float next = INFINITY;
        for (uint32_t i = 0; i < walk_count; i++) {
            const key_times *times = &motion->times[walks[i].times];
            if (walks[i].passed_count < times->count) next = fminf(next, times->seconds[walks[i].passed_count]);
        }
        if (next == INFINITY) break;
        // Up to its next key a stepped track holds what it had, while the others have come to theirs.
        if (is_any_stepped) {
            read_weights(motion, tracks, count, walks, walk_count, next, places, weights);
            visit(payload, weights);
        }
        for (uint32_t i = 0; i < walk_count; i++) {
            const key_times *times = &motion->times[walks[i].times];
            walks[i].passed_count +=
                walks[i].passed_count < times->count && times->seconds[walks[i].passed_count] == next;
        }
        read_weights(motion, tracks, count, walks, walk_count, next, places, weights);
        visit(payload, weights);
    }
    core_api->arena_reset_to(arena, mark);
}

// ---- making what it holds, once its skeleton is there

// How many floats a key of kind has.
static uint32_t count_floats(cog_motion_track_kind kind) {
    return kind == COG_MOTION_TRACK_TURN ? 4 : kind == COG_MOTION_TRACK_MORPH ? 1 : 3;
}

static cog_quat read_turn(const float *values) {
    return mesh_anim_make_unit((cog_quat){values[0], values[1], values[2], values[3]});
}

static float get_dot(cog_quat a, cog_quat b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

// Whether two rotations, each 1 long, are one as far as 16 bits tell.
static bool is_same_turn(cog_quat a, cog_quat b) {
    constexpr float tolerance = 0.5f / turn_scale;
    const float sign = get_dot(a, b) < 0 ? -1 : 1;
    return fabsf(a.x - sign * b.x) <= tolerance && fabsf(a.y - sign * b.y) <= tolerance &&
           fabsf(a.z - sign * b.z) <= tolerance && fabsf(a.w - sign * b.w) <= tolerance;
}

// Whether two places, scales or weights, of count floats, are one but for what an exporter's arithmetic loses, whatever
// unit they are in.
static bool is_same_vector(const float *a, const float *b, uint32_t count) {
    float largest = 0, difference = 0;
    for (uint32_t i = 0; i < count; i++) {
        largest = fmaxf(largest, fmaxf(fabsf(a[i]), fabsf(b[i])));
        difference = fmaxf(difference, fabsf(a[i] - b[i]));
    }
    return difference <= 1e-5f * largest;
}

static bool is_same_key(cog_motion_track_kind kind, const float *a, const float *b) {
    return kind == COG_MOTION_TRACK_TURN ? is_same_turn(read_turn(a), read_turn(b))
                                         : is_same_vector(a, b, count_floats(kind));
}

static bool is_unchanging(const cog_motion_track *given) {
    const uint32_t float_count = count_floats(given->kind);
    for (uint32_t i = 1; i < given->key_count; i++)
        if (!is_same_key(given->kind, given->values, given->values + (size_t)i * float_count)) return false;
    return true;
}

static bool is_at_rest(const cog_motion_track *given, const cog_transform *rest) {
    const float *stands = given->kind == COG_MOTION_TRACK_TURN   ? &rest->rotation.x
                          : given->kind == COG_MOTION_TRACK_MOVE ? &rest->position.x
                                                                 : &rest->scale.x;
    return is_same_key(given->kind, given->values, stands);
}

// A motion's key times while it is made, each found by its hash, since a file may have as many as it has tracks.
typedef struct times_table {
    key_times *items; // the first in no slot
    uint32_t count;
    uint32_t *slots; // which of items, 0 for a free one
    size_t slot_count; // a power of 2, at least twice how many there may be
} times_table;

static bool has_times(const key_times *times, const cog_motion_track *given) {
    return times->count == given->key_count &&
           (times->seconds == given->times ||
            memcmp(times->seconds, given->times, given->key_count * sizeof(float)) == 0);
}

// The slot that has the times that given's keys stand at, or the free one they would take.
static uint32_t *find_slot(const times_table *table, const cog_motion_track *given) {
    uint64_t hash = 0;
    for (uint32_t i = 0; i < given->key_count; i++) {
        uint32_t word;
        memcpy(&word, &given->times[i], sizeof word);
        hash = (hash ^ word) * 0x9e3779b97f4a7c15u;
    }
    size_t at = (size_t)(hash >> 32) & (table->slot_count - 1);
    while (table->slots[at] && !has_times(&table->items[table->slots[at]], given))
        at = (at + 1) & (table->slot_count - 1);
    return &table->slots[at];
}

// The one of table's key times that given's keys stand at, added where none is.
static uint32_t find_times(times_table *table, const cog_motion_track *given) {
    // The one before's as a rule: a clip's targets have one array of them.
    const key_times *last = &table->items[table->count - 1];
    if (table->count > 1 && last->seconds == given->times && last->count == given->key_count) return table->count - 1;
    uint32_t *slot = find_slot(table, given);
    if (*slot) return *slot;
    table->items[table->count] = (key_times){given->key_count, given->times};
    return *slot = table->count++;
}

// Where given's keys go, after the *key_count that others of their form take, among which it counts them: its first
// alone, at the first of times, where they are all one.
static track_keys place_keys(const cog_motion_track *given, bool is_still, times_table *times, uint32_t *key_count) {
    const track_keys keys = {.times = is_still ? 0 : find_times(times, given),
                             .first = *key_count,
                             .is_stepped = given->is_stepped};
    *key_count += is_still ? 1 : given->key_count;
    return keys;
}

static void pack_turns(packed_turn *to, const float *values, uint32_t count) {
    cog_quat before = {};
    for (uint32_t i = 0; i < count; i++, values += 4) {
        cog_quat turn = read_turn(values);
        if (get_dot(before, turn) < 0) turn = (cog_quat){-turn.x, -turn.y, -turn.z, -turn.w};
        to[i] = (packed_turn){{(int16_t)lrintf(turn.x * turn_scale), (int16_t)lrintf(turn.y * turn_scale),
                               (int16_t)lrintf(turn.z * turn_scale), (int16_t)lrintf(turn.w * turn_scale)}};
        before = turn;
    }
}

// The motion that desc gives on skeleton, in one block with all it points to. NULL, with *missing its name, for a joint
// the skeleton has not.
static mesh_anim_motion *build_motion(const mesh_anim_skeleton *skeleton, const cog_motion_desc *desc,
                                      const char **missing) {
    static const float at_start = 0;
    cog_arena *arena = core_api->get_thread_arena();
    track *tracks = COG_ARENA_ALLOC_ARRAY(arena, track, desc->track_count);
    const cog_motion_track **sources = COG_ARENA_ALLOC_ARRAY(arena, const cog_motion_track *, desc->track_count);
    morph_track *morph_tracks = COG_ARENA_ALLOC_ARRAY(arena, morph_track, desc->track_count);
    const cog_motion_track **morph_sources = COG_ARENA_ALLOC_ARRAY(arena, const cog_motion_track *, desc->track_count);
    uint32_t *resting = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, desc->track_count);
    key_times *times = COG_ARENA_ALLOC_ARRAY(arena, key_times, (size_t)desc->track_count + 1);
    times[0] = (key_times){1, &at_start};
    times_table table = {.items = times, .count = 1, .slot_count = 2};
    while (table.slot_count < 2 * (size_t)desc->track_count) table.slot_count *= 2;
    table.slots = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, table.slot_count);
    memset(table.slots, 0, table.slot_count * sizeof *table.slots);
    uint32_t track_count = 0, turn_count = 0, vector_count = 0, resting_count = 0;
    uint32_t morph_track_count = 0, weight_count = 0;
    float first = INFINITY, last = -INFINITY;
    for (uint32_t i = 0; i < desc->track_count; i++) {
        const cog_motion_track *given = &desc->tracks[i];
        first = fminf(first, given->times[0]);
        last = fmaxf(last, given->times[given->key_count - 1]);
        const bool is_still = is_unchanging(given);
        if (given->kind == COG_MOTION_TRACK_MORPH) {
            morph_sources[morph_track_count] = given;
            morph_tracks[morph_track_count++] =
                (morph_track){core_api->string_keep(given->target),
                              place_keys(given, is_still, &table, &weight_count)};
            continue;
        }
        const uint32_t joint = mesh_anim_find_joint(skeleton, given->joint);
        if (joint == mesh_anim_no_joint) {
            *missing = given->joint;
            return nullptr;
        }
        const cog_transform rest = mesh_anim_get_place(skeleton->rest.places, joint);
        if (is_still && is_at_rest(given, &rest)) {
            if (given->kind == COG_MOTION_TRACK_TURN) resting[resting_count++] = joint;
            continue;
        }
        uint32_t *key_count = given->kind == COG_MOTION_TRACK_TURN ? &turn_count : &vector_count;
        sources[track_count] = given;
        tracks[track_count++] =
            (track){joint, given->kind, place_keys(given, is_still, &table, key_count)};
    }
    const uint32_t times_count = table.count;
    size_t second_count = 0;
    for (uint32_t i = 0; i < times_count; i++) second_count += times[i].count;

    mesh_anim_motion *motion =
        core_api->alloc(sizeof *motion + times_count * sizeof *times + morph_track_count * sizeof *morph_tracks +
                        track_count * sizeof *tracks + vector_count * sizeof(cog_vec3) +
                        (second_count + weight_count) * sizeof(float) +
                        resting_count * sizeof *resting + turn_count * sizeof(packed_turn));
    key_times *kept_times = (key_times *)(motion + 1);
    morph_track *kept_morph_tracks = (morph_track *)(kept_times + times_count);
    track *kept_tracks = (track *)(kept_morph_tracks + morph_track_count);
    cog_vec3 *vectors = (cog_vec3 *)(kept_tracks + track_count);
    float *seconds = (float *)(vectors + vector_count);
    float *weights = seconds + second_count;
    uint32_t *kept_resting = (uint32_t *)(weights + weight_count);
    packed_turn *turns = (packed_turn *)(kept_resting + resting_count);
    if (resting_count) memcpy(kept_resting, resting, resting_count * sizeof *resting);
    for (uint32_t i = 0; i < track_count; i++) {
        const uint32_t key_count = times[tracks[i].keys.times].count, first_key = tracks[i].keys.first;
        const float *values = sources[i]->values;
        kept_tracks[i] = tracks[i];
        if (tracks[i].kind == COG_MOTION_TRACK_TURN) pack_turns(&turns[first_key], values, key_count);
        else memcpy(&vectors[first_key], values, key_count * sizeof *vectors);
    }
    for (uint32_t i = 0; i < morph_track_count; i++) {
        kept_morph_tracks[i] = morph_tracks[i];
        memcpy(&weights[morph_tracks[i].keys.first], morph_sources[i]->values,
               times[morph_tracks[i].keys.times].count * sizeof *weights);
    }
    for (uint32_t i = 0; i < times_count; i++) {
        kept_times[i] = (key_times){times[i].count, seconds};
        for (uint32_t key = 0; key < times[i].count; key++) *seconds++ = i ? times[i].seconds[key] - first : 0;
    }
    *motion = (mesh_anim_motion){
        .skeleton = desc->skeleton,
        .length = desc->track_count ? last - first : 0,
        .track_count = track_count,
        .morph_track_count = morph_track_count,
        .times_count = times_count,
        .resting_count = resting_count,
        .is_of_joints = morph_track_count < desc->track_count,
        .tracks = kept_tracks,
        .morph_tracks = kept_morph_tracks,
        .resting = kept_resting,
        .times = kept_times,
        .turns = turns,
        .vectors = vectors,
        .weights = weights,
    };
    return motion;
}

// ---- the resource

typedef struct motion_resource {
    mesh_anim_listed_motion listed;
    uint32_t holds; // atomically: the resource's, and its making's until that is over
    bool destroyed; // atomically
    uint64_t handle;
    cog_motion_desc *waiting; // a copy of its desc while its skeleton loads
    mesh_anim_motion *made;   // once READY
} motion_resource;

static void free_queued(void *data) {
    motion_resource *resource = *(motion_resource **)data;
    mesh_anim_drop_boxes(resource->made);
    core_api->free(resource->waiting);
    core_api->free(resource->made);
    core_api->free(resource);
}

static void let_go(motion_resource *resource) {
    if (__atomic_sub_fetch(&resource->holds, 1, __ATOMIC_ACQ_REL)) return;
    platform_api->loop_queue(free_queued, &resource, sizeof resource);
}

static void destroy(void *object) {
    motion_resource *resource = object;
    mesh_anim_unlist_motion(&resource->listed);
    __atomic_store_n(&resource->destroyed, true, __ATOMIC_RELEASE);
    mesh_anim_tell_resource_changed();
    let_go(resource);
}

static const cog_resource_type motion_type = {.name = "motion", .destroy = destroy};

// Fails call for a motion that has failed: its file does not have it, or else why, NULL for silently.
static void fail_call(const char *call, cog_motion motion, const char *why) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const char *missing = mesh_anim_find_missing(motion);
    if (missing) why = missing;
    if (why) core_api->fail_at_call(call, "%s", why);
    core_api->arena_reset_to(arena, mark);
}

cog_motion mesh_anim_motion_get(const char *id) {
    static const char call[] = "mesh_anim_api->motion_get";
    void *ready;
    const cog_motion motion = {core_api->resource_get(id, &motion_type, call, &ready).id};
    if (!motion.id || ready) return motion;
    if (mesh_anim_get_motion_state(motion) == COG_RESOURCE_PENDING) mesh_anim_ask_for_motion(motion);
    else fail_call(call, motion, nullptr);
    return motion;
}

cog_resource_state mesh_anim_get_motion_state(cog_motion motion) {
    cog_resource_state state;
    core_api->resource_object(motion.id, &motion_type, nullptr, &state, nullptr);
    return state;
}

void mesh_anim_motion_destroy(cog_motion motion) {
    core_api->resource_destroy(motion.id, &motion_type, "mesh_anim_api->motion_destroy");
}

const mesh_anim_motion *mesh_anim_read_motion(cog_motion motion) {
    cog_resource_state state;
    const motion_resource *resource =
        core_api->resource_object(motion.id, &motion_type, nullptr, &state, nullptr);
    return state == COG_RESOURCE_READY ? resource->made : nullptr;
}

bool mesh_anim_check_motion(cog_motion motion, const char *call) {
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    core_api->resource_object_why(motion.id, &motion_type, call, &state, why);
    if (state != COG_RESOURCE_FAILED) return true;
    if (why[0]) fail_call(call, motion, why);
    return false;
}

// Makes resource READY from desc on skeleton, or FAILED: with skeleton, which is then NULL, or for a joint it has not.
static void finish(motion_resource *resource, const mesh_anim_skeleton *skeleton, const cog_motion_desc *desc) {
    if (__atomic_load_n(&resource->destroyed, __ATOMIC_ACQUIRE)) return;
    if (!skeleton) {
        core_api->resource_failed(resource->handle, resource, "its skeleton failed");
        return;
    }
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const char *missing;
    resource->made = build_motion(skeleton, desc, &missing);
    core_api->arena_reset_to(arena, mark);
    if (!resource->made) {
        core_api->resource_failed(resource->handle, resource, "its skeleton has no joint \"%s\"", missing);
        return;
    }
    core_api->resource_ready(resource->handle, resource);
    mesh_anim_tell_resource_changed();
}

// The queued making: tries again at the next frame while the skeleton loads, then lets go of its hold.
static void finish_queued(void *data) {
    motion_resource *resource = *(motion_resource **)data;
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    const mesh_anim_skeleton *skeleton =
        mesh_anim_read_skeleton_state(resource->waiting->skeleton, nullptr, &state, why);
    if (state == COG_RESOURCE_PENDING && !__atomic_load_n(&resource->destroyed, __ATOMIC_ACQUIRE)) {
        platform_api->loop_queue(finish_queued, &resource, sizeof resource);
        return;
    }
    finish(resource, skeleton, resource->waiting);
    core_api->free(resource->waiting);
    resource->waiting = nullptr;
    let_go(resource);
}

// ---- its create

// Why the track cannot be, NULL where it can.
static const char *find_track_problem(const cog_motion_track *given) {
    if (given->kind > COG_MOTION_TRACK_MORPH) return "is of a kind that is no cog_motion_track_kind";
    if (given->kind == COG_MOTION_TRACK_MORPH) {
        if (!given->target) return "names no morph target";
        if (given->joint) return "is a morph target's and names a joint";
    } else {
        if (!given->joint || !*given->joint) return "names no joint";
        if (given->target) return "is a joint's and names a morph target";
    }
    if (!given->key_count || !given->times || !given->values) return "has no key";
    for (uint32_t i = 0; i < given->key_count; i++) {
        if (!isfinite(given->times[i])) return "has a time that is not a finite number";
        if (i && given->times[i] <= given->times[i - 1]) return "has times that do not rise";
    }
    const size_t float_count = (size_t)given->key_count * count_floats(given->kind);
    for (size_t i = 0; i < float_count; i++)
        if (!isfinite(given->values[i])) return "has a value that is not a finite number";
    return nullptr;
}

// The name of what the track moves.
static const char *get_moved_name(const cog_motion_track *given) {
    return given->kind == COG_MOTION_TRACK_MORPH ? given->target : given->joint;
}

static int compare_tracks(const void *a, const void *b) {
    const cog_motion_track *left = *(const cog_motion_track *const *)a, *right = *(const cog_motion_track *const *)b;
    const int by_name = strcmp(get_moved_name(left), get_moved_name(right));
    return by_name ? by_name : (int)left->kind - (int)right->kind;
}

// Whether desc describes a motion, failing the call with why if not.
static bool check_desc(const cog_motion_desc *desc, const char *call) {
    const char *wrong = !desc                                  ? "desc is NULL"
                        : !desc->skeleton.id                   ? "desc->skeleton is 0"
                        : desc->track_count && !desc->tracks ? "desc->tracks is NULL"
                                                               : nullptr;
    if (wrong) {
        core_api->fail_at_call(call, "%s", wrong);
        return false;
    }
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const cog_motion_track **sorted = COG_ARENA_ALLOC_ARRAY(arena, const cog_motion_track *, desc->track_count);
    bool is_right = true;
    for (uint32_t i = 0; i < desc->track_count && is_right; i++) {
        sorted[i] = &desc->tracks[i];
        const char *problem = find_track_problem(sorted[i]);
        if (problem) core_api->fail_at_call(call, "tracks[%" PRIu32 "] %s", i, problem);
        is_right = !problem;
    }
    if (is_right && desc->track_count) qsort(sorted, desc->track_count, sizeof *sorted, compare_tracks);
    for (uint32_t i = 1; i < desc->track_count && is_right; i++) {
        is_right = compare_tracks(&sorted[i - 1], &sorted[i]) != 0;
        if (is_right) continue;
        if (sorted[i]->kind == COG_MOTION_TRACK_MORPH)
            core_api->fail_at_call(call, "two tracks are for morph target \"%s\"", sorted[i]->target);
        else core_api->fail_at_call(call, "two tracks of one kind are for joint \"%s\"", sorted[i]->joint);
    }
    core_api->arena_reset_to(arena, mark);
    return is_right;
}

// Copies size bytes to *room, which it moves past them.
static const void *copy_bytes(char **room, const void *from, size_t size) {
    void *to = memcpy(*room, from, size);
    *room += size;
    return to;
}

// desc copied with all it points to, in one block: the floats first, which their alignment asks for.
static cog_motion_desc *copy_desc(const cog_motion_desc *desc) {
    size_t size = sizeof *desc + desc->track_count * sizeof *desc->tracks;
    for (uint32_t i = 0; i < desc->track_count; i++) {
        const cog_motion_track *given = &desc->tracks[i];
        size += given->key_count * (1 + count_floats(given->kind)) * sizeof(float) + strlen(get_moved_name(given)) + 1;
    }
    cog_motion_desc *copy = core_api->alloc(size);
    cog_motion_track *tracks = (cog_motion_track *)(copy + 1);
    char *room = (char *)(tracks + desc->track_count);
    for (uint32_t i = 0; i < desc->track_count; i++) {
        const cog_motion_track *given = &desc->tracks[i];
        const size_t times_size = given->key_count * sizeof(float);
        tracks[i] = *given;
        tracks[i].times = copy_bytes(&room, given->times, times_size);
        tracks[i].values = copy_bytes(&room, given->values, times_size * count_floats(given->kind));
    }
    for (uint32_t i = 0; i < desc->track_count; i++) {
        const char *name = get_moved_name(&desc->tracks[i]);
        const char **copied = tracks[i].kind == COG_MOTION_TRACK_MORPH ? &tracks[i].target : &tracks[i].joint;
        *copied = copy_bytes(&room, name, strlen(name) + 1);
    }
    *copy = (cog_motion_desc){desc->skeleton, tracks, desc->track_count};
    return copy;
}

cog_motion mesh_anim_motion_create(cog_resource res, const cog_motion_desc *desc) {
    static const char call[] = "mesh_anim_api->motion_create";
    if (!res.id || !check_desc(desc, call)) return (cog_motion){};
    // why is empty for a FAILED skeleton only where the read failed call itself: a stale one or another type's.
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    const mesh_anim_skeleton *skeleton = mesh_anim_read_skeleton_state(desc->skeleton, call, &state, why);
    if (state == COG_RESOURCE_FAILED && !why[0]) return (cog_motion){};
    const bool is_waiting = state == COG_RESOURCE_PENDING;
    motion_resource *resource = core_api->alloc_zero(sizeof *resource);
    resource->holds = 2;
    resource->handle = res.id;
    if (is_waiting) resource->waiting = copy_desc(desc);
    mesh_anim_list_motion(&resource->listed, res.id);
    // Refused or dropped, resource was destroyed, and its making only lets go of it.
    const uint64_t handle = core_api->resource_put(res, &motion_type, resource, COG_RESOURCE_PENDING, call);
    if (is_waiting) {
        platform_api->loop_queue(finish_queued, &resource, sizeof resource);
    } else {
        finish(resource, skeleton, desc);
        let_go(resource);
    }
    return (cog_motion){handle};
}
