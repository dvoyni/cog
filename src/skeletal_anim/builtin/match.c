// A motion or a skin on another skeleton than its own (architecture.md, Skeletal animation, Motions): the joints of the
// two skeletons matched by their names, once for each pair, and how far the one's proportions are from the other's.
//
// A match is kept with the skeleton it is for, in a list that threads read with no lock while another match is added:
// one never changes once it is there. It goes just before either of its skeletons is freed, on the main thread, at step
// 2 of a frame, so whoever finds it keeps it until the frame ends, as the skeletons.

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct {
    cog_mutex lock;             // held to add a match and to drop one
    skeletal_anim_match *first; // of all there are, by next_kept
} kept;

// ---- proportions

// How many times as large as in its own space a thing is in the character's, for the space that joint's place is in.
static float get_parent_size(const skeletal_anim_skeleton *skeleton, uint32_t joint) {
    const uint32_t parent = skeleton->parents[joint];
    if (parent == skeletal_anim_no_joint) return 1;
    const skeletal_anim_vector *rows = skeleton->rest.matrices[parent].rows;
    const cog_vec3 x = {rows[0][0], rows[0][1], rows[0][2]}, y = {rows[1][0], rows[1][1], rows[1][2]},
                   z = {rows[2][0], rows[2][1], rows[2][2]};
    return cbrtf(fabsf(cog_vec3_dot(cog_vec3_cross(x, y), z)));
}

// How high joints stand at rest in the character's space, from the lowest to the highest.
typedef struct height_range {
    float lowest, highest;
} height_range;

static void add_height(height_range *range, const skeletal_anim_skeleton *skeleton, uint32_t joint) {
    const float height = skeleton->rest.matrices[joint].rows[1][3];
    range->lowest = fminf(range->lowest, height);
    range->highest = fmaxf(range->highest, height);
}

// How many times as large as from to is, or 1 where the two do not tell.
static float get_ratio(float to, float from) {
    const float ratio = to / from;
    return isfinite(ratio) && ratio != 0 ? ratio : 1;
}

// A joint as it stands at rest in one of the two skeletons.
typedef struct resting_joint {
    cog_transform place;
    float parent_size;
    float height; // of its skeleton's joints that the two share
} resting_joint;

static resting_joint get_resting_joint(const skeletal_anim_skeleton *skeleton, uint32_t joint,
                                       const height_range *range) {
    return (resting_joint){skeletal_anim_get_place(skeleton->rest.places, joint), get_parent_size(skeleton, joint),
                           range->highest - range->lowest};
}

// Whether it stands so near its parent that how far gives no proportion.
static bool is_at_parent(const resting_joint *joint) {
    return cog_vec3_length(joint->place.position) * joint->parent_size <= 1e-3f * joint->height;
}

// How a joint that stands as from in the skeleton a motion was made for is moved where it stands as to.
static skeletal_anim_proportion make_proportion(const resting_joint *from, const resting_joint *to) {
    const cog_vec3 *own = &to->place.position, *other = &from->place.position;
    const float share = is_at_parent(from) || is_at_parent(to)
                            ? get_ratio(to->height, from->height) * get_ratio(from->parent_size, to->parent_size)
                            : get_ratio(cog_vec3_length(*own), cog_vec3_length(*other));
    const cog_vec3 *own_scale = &to->place.scale, *scale = &from->place.scale;
    return (skeletal_anim_proportion){
        .move = share,
        .offset = {own->x - other->x * share, own->y - other->y * share, own->z - other->z * share},
        .scale = {get_ratio(own_scale->x, scale->x), get_ratio(own_scale->y, scale->y),
                  get_ratio(own_scale->z, scale->z)},
    };
}

// ---- made, found and dropped

// The match of source, made_for's object, with skeleton, in one block.
static skeletal_anim_match *make_match(const skeletal_anim_skeleton *skeleton, const skeletal_anim_skeleton *source,
                                       cog_skeleton made_for) {
    const uint32_t count = source->joint_count;
    skeletal_anim_match *match =
        core_api->alloc(sizeof *match + count * (sizeof(skeletal_anim_proportion) + sizeof(uint32_t)));
    skeletal_anim_proportion *proportions = (skeletal_anim_proportion *)(match + 1);
    uint32_t *joints = (uint32_t *)(proportions + count);
    uint32_t shared_count = 0;
    height_range from_range = {INFINITY, -INFINITY}, to_range = from_range;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t joint = source->names[i].joint;
        joints[joint] = skeletal_anim_find_joint(skeleton, source->names[i].name);
        if (joints[joint] == skeletal_anim_no_joint) continue;
        shared_count++;
        add_height(&from_range, source, joint);
        add_height(&to_range, skeleton, joints[joint]);
    }
    for (uint32_t i = 0; i < count; i++) {
        if (joints[i] == skeletal_anim_no_joint) continue;
        const resting_joint from = get_resting_joint(source, i, &from_range);
        const resting_joint to = get_resting_joint(skeleton, joints[i], &to_range);
        proportions[i] = make_proportion(&from, &to);
    }
    *match = (skeletal_anim_match){.made_for = made_for,
                                   .source = source,
                                   .joints = joints,
                                   .proportions = proportions,
                                   .shared_count = shared_count,
                                   .skeleton = skeleton};
    return match;
}

static skeletal_anim_match *find_match(skeletal_anim_match *const *matches, cog_skeleton made_for) {
    skeletal_anim_match *match = __atomic_load_n(matches, __ATOMIC_ACQUIRE);
    while (match && match->made_for.id != made_for.id) match = match->next;
    return match;
}

// How a log line names skeleton: by its id, or by its handle for one made in code, in the thread's arena.
static const char *describe_skeleton(cog_skeleton skeleton) {
    const char *id = core_api->resource_id_of(skeleton.id);
    const size_t size = id ? strlen(id) + sizeof "\"\"" : sizeof "0x0123456789abcdef";
    char *name = core_api->arena_alloc(core_api->get_thread_arena(), size, 1);
    if (id) snprintf(name, size, "\"%s\"", id);
    else snprintf(name, size, "0x%016" PRIx64, skeleton.id);
    return name;
}

// The match of made_for with skeleton, skeleton_id's object, made where there is none yet. NULL where made_for is not
// there or no joint of the two has one name, the latter an error, logged once.
static skeletal_anim_match *get_match(const skeletal_anim_skeleton *skeleton, cog_skeleton skeleton_id,
                                      cog_skeleton made_for) {
    skeletal_anim_match **matches = &((skeletal_anim_skeleton *)skeleton)->matches;
    skeletal_anim_match *match = find_match(matches, made_for);
    if (!match) {
        char why[COG_RESOURCE_WHY_SIZE];
        cog_resource_state state;
        const skeletal_anim_skeleton *source = skeletal_anim_read_skeleton_state(made_for, nullptr, &state, why);
        if (!source) return nullptr;
        core_api->mutex_lock(&kept.lock);
        match = find_match(matches, made_for);
        const bool is_new = !match;
        if (is_new) {
            match = make_match(skeleton, source, made_for);
            match->next = *matches;
            match->next_kept = kept.first;
            kept.first = match;
            __atomic_store_n(matches, match, __ATOMIC_RELEASE);
        }
        core_api->mutex_unlock(&kept.lock);
        if (is_new && !match->shared_count) {
            core_api->log(COG_LOG_ERROR, "skeletal_anim: skeletons %s and %s have no joint of one name, so no motion "
                                         "or skin made for the second fits the first",
                          describe_skeleton(skeleton_id), describe_skeleton(made_for));
        }
    }
    return match->shared_count ? match : nullptr;
}

// Whether this is the first ask of told, which is true from then on.
static bool is_first_told(bool *told) {
    return !__atomic_load_n(told, __ATOMIC_RELAXED) && !__atomic_exchange_n(told, true, __ATOMIC_RELAXED);
}

const skeletal_anim_match *skeletal_anim_match_motion(const skeletal_anim_skeleton *skeleton, cog_skeleton skeleton_id,
                                                      cog_skeleton made_for) {
    skeletal_anim_match *match = get_match(skeleton, skeleton_id, made_for);
    if (match && match->shared_count < skeleton->joint_count && is_first_told(&match->is_told_of_motions)) {
        core_api->log(COG_LOG_INFO, "skeletal_anim: %" PRIu32 " of the %" PRIu32 " joints of skeleton %s are not in "
                                    "%s, and stand at rest in the motions made for that one",
                      skeleton->joint_count - match->shared_count, skeleton->joint_count,
                      describe_skeleton(skeleton_id), describe_skeleton(made_for));
    }
    return match;
}

const skeletal_anim_match *skeletal_anim_match_skin(const skeletal_anim_skeleton *skeleton, cog_skeleton skeleton_id,
                                                    cog_skeleton made_for) {
    skeletal_anim_match *match = get_match(skeleton, skeleton_id, made_for);
    if (match && match->shared_count < match->source->joint_count && is_first_told(&match->is_told_of_skins)) {
        core_api->log(COG_LOG_INFO, "skeletal_anim: %" PRIu32 " of the %" PRIu32 " joints of skeleton %s are not in "
                                    "%s, on which a skin made for the first has them stiff on the joints above them",
                      match->source->joint_count - match->shared_count, match->source->joint_count,
                      describe_skeleton(made_for), describe_skeleton(skeleton_id));
    }
    return match;
}

void skeletal_anim_drop_matches(const skeletal_anim_skeleton *skeleton) {
    core_api->mutex_lock(&kept.lock);
    for (skeletal_anim_match **place = &kept.first; *place;) {
        skeletal_anim_match *match = *place;
        if (match->skeleton != skeleton && match->source != skeleton) {
            place = &match->next_kept;
            continue;
        }
        *place = match->next_kept;
        skeletal_anim_match **listed = &((skeletal_anim_skeleton *)match->skeleton)->matches;
        while (*listed != match) listed = &(*listed)->next;
        *listed = match->next;
        core_api->free(match);
    }
    core_api->mutex_unlock(&kept.lock);
}
