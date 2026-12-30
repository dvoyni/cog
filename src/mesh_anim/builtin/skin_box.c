// The boxes of a skin as a skeleton wears it (architecture.md, Skeletal animation, Boxes): the one that a motion keeps
// its vertices in, made of poses along the motion at its first ask and kept, the rest pose's, how much longer the
// joints make what morph targets do, the character's height, and how far a joint that is turned swings them. It knows
// no scene and no character.
//
// A box is found by the objects it was made of, and goes just before any of them is freed. All of it is for the main
// thread alone, on which a scene is updated and a resource freed.

#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

typedef mesh_anim_vector vector;

// So many poses are taken for each second of a motion: between them a body leaves the box by over 1% of its height in
// 0.3% of moments, by the research (https://github.com/dvoyni/cog/issues/2293).
constexpr float poses_a_second = 15;

// ---- a box and what is put in it

bool mesh_anim_is_empty_box(const cog_box *box) {
    return !(box->min.x <= box->max.x);
}

cog_box mesh_anim_join_boxes(const cog_box *a, const cog_box *b) {
    return (cog_box){{fminf(a->min.x, b->min.x), fminf(a->min.y, b->min.y), fminf(a->min.z, b->min.z)},
                     {fmaxf(a->max.x, b->max.x), fmaxf(a->max.y, b->max.y), fmaxf(a->max.z, b->max.z)}};
}

// The box, in the space that matrix leads to, of a joint's reach.
static cog_box move_reach(const mesh_anim_matrix *matrix, const cog_box *reach) {
    const vector low = {reach->min.x, reach->min.y, reach->min.z, 1};
    const vector high = {reach->max.x, reach->max.y, reach->max.z, 1};
    float least[3], most[3];
    for (int i = 0; i < 3; i++) {
        const vector a = matrix->rows[i] * low, b = matrix->rows[i] * high;
        const vector smaller = __builtin_elementwise_min(a, b), larger = __builtin_elementwise_max(a, b);
        least[i] = smaller[0] + smaller[1] + smaller[2] + smaller[3];
        most[i] = larger[0] + larger[1] + larger[2] + larger[3];
    }
    return (cog_box){{least[0], least[1], least[2]}, {most[0], most[1], most[2]}};
}

// Whether any vertex follows a joint of that reach.
static bool is_followed(const cog_box *reach) {
    static const cog_box zeros = {};
    return memcmp(reach, &zeros, sizeof zeros) != 0;
}

// The matrices that worn's skin counts its joints into, where the skeleton's stand as matrices. arena's where the skin
// is another skeleton's.
static const mesh_anim_matrix *fit_to_skin(const mesh_anim_worn_skin *worn,
                                           const mesh_anim_matrix *matrices, cog_arena *arena) {
    if (!worn->match) return matrices;
    const mesh_anim_skeleton *source = worn->match->source;
    mesh_anim_matrix *fitted = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_matrix, source->joint_count);
    mesh_anim_fit_matrices(matrices, worn->match->joints, source->parents, source->rest.places,
                           source->joint_count, fitted);
    return fitted;
}

// How many times as long matrix makes a vector at the most: exact where the axes stay square to each other, and a
// little more where they do not.
static float measure_stretch(const mesh_anim_matrix *matrix) {
    float longest = 0; // squared
    for (int axis = 0; axis < 3; axis++) {
        vector products = {}; // of where the axis goes by where each of the three does
        for (int row = 0; row < 3; row++) products += matrix->rows[row] * matrix->rows[row][axis];
        longest = fmaxf(longest, fabsf(products[0]) + fabsf(products[1]) + fabsf(products[2]));
    }
    return sqrtf(longest);
}

// Puts in worn_box the vertices of worn's skin where the skeleton's joints stand as matrices.
static void add_pose(mesh_anim_worn_box *worn_box, const mesh_anim_worn_skin *worn, const mesh_anim_matrix *matrices,
                     cog_arena *arena) {
    const mesh_anim_skin *skin = worn->skin;
    const mesh_anim_matrix *fitted = fit_to_skin(worn, matrices, arena);
    for (uint32_t i = 0; i < skin->joint_count; i++) {
        if (!is_followed(&skin->reaches[i])) continue;
        const mesh_anim_matrix *joint = &fitted[skin->joints[i]];
        const mesh_anim_matrix from_mesh = mesh_anim_multiply(joint, &skin->inverse_binds[i]);
        const cog_box moved = move_reach(joint, &skin->reaches[i]);
        worn_box->box = mesh_anim_join_boxes(&worn_box->box, &moved);
        worn_box->stretch = fmaxf(worn_box->stretch, measure_stretch(&from_mesh));
    }
}

// The box of worn's skin in all of motion, or in the rest pose for NULL.
static mesh_anim_worn_box make_box(const mesh_anim_worn_skin *worn, const mesh_anim_motion *motion,
                                   const mesh_anim_match *match) {
    const mesh_anim_skeleton *skeleton = worn->skeleton;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    mesh_anim_worn_box box = {.box = mesh_anim_empty_box};
    if (!motion) {
        add_pose(&box, worn, skeleton->rest.matrices, arena);
        core_api->arena_reset_to(arena, mark);
        return box;
    }
    const uint32_t group_count = (skeleton->joint_count + 3) / 4;
    mesh_anim_places *places = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_places, group_count);
    mesh_anim_matrix *matrices = COG_ARENA_ALLOC_ARRAY(arena, mesh_anim_matrix, skeleton->joint_count);
    const size_t pose_mark = core_api->arena_mark(arena);
    const float length = mesh_anim_get_motion_length(motion);
    // The first pose and the last are the motion's own ends.
    const uint32_t step_count = (uint32_t)ceilf(length * poses_a_second);
    for (uint32_t i = 0; i <= step_count; i++) {
        memcpy(places, skeleton->rest.places, group_count * sizeof *places);
        mesh_anim_read_places(motion, i ? length * (float)i / (float)step_count : 0, match, places);
        mesh_anim_work_out_matrices(skeleton->parents, skeleton->joint_count, places, matrices);
        add_pose(&box, worn, matrices, arena);
        core_api->arena_reset_to(arena, pose_mark);
    }
    core_api->arena_reset_to(arena, mark);
    return box;
}

// ---- the boxes kept

enum { MADE_OF_COUNT = 5 };

typedef struct kept_box {
    // The skeleton, the skin and the motion, then the skeletons that the last two were made for where they are others:
    // NULL for none, and all of them in a free slot.
    const void *made_of[MADE_OF_COUNT];
    mesh_anim_worn_box box;
    float height; // the character's, with the rest pose's box alone
} kept_box;

static struct {
    kept_box *slots;
    uint32_t capacity; // a power of 2, or 0
    uint32_t count;    // at most half of capacity
} kept;

// The slot of slots with the box made of made_of, or the free one it would take.
static kept_box *find_slot(kept_box *slots, uint32_t capacity, const void *const made_of[MADE_OF_COUNT]) {
    uint64_t mixed = 0;
    for (int i = 0; i < MADE_OF_COUNT; i++) mixed = (mixed ^ (uintptr_t)made_of[i]) * 0x9e3779b97f4a7c15u;
    uint32_t at = (uint32_t)(mixed >> 32) & (capacity - 1);
    while (slots[at].made_of[0] && memcmp(slots[at].made_of, made_of, sizeof slots[at].made_of) != 0)
        at = (at + 1) & (capacity - 1);
    return &slots[at];
}

static bool is_made_of(const kept_box *box, const void *object) {
    for (int i = 0; i < MADE_OF_COUNT; i++)
        if (box->made_of[i] == object) return true;
    return false;
}

// Moves the boxes into capacity slots, but for those made of gone, NULL for none.
static void move_boxes(uint32_t capacity, const void *gone) {
    kept_box *slots = core_api->alloc_zero(capacity * sizeof *slots);
    kept.count = 0;
    for (uint32_t i = 0; i < kept.capacity; i++) {
        const kept_box *box = &kept.slots[i];
        if (!box->made_of[0] || (gone && is_made_of(box, gone))) continue;
        *find_slot(slots, capacity, box->made_of) = *box;
        kept.count++;
    }
    core_api->free(kept.slots);
    kept.slots = slots;
    kept.capacity = capacity;
}

// The longest side of the box of skeleton's joints at rest and of those of its vertices that box holds.
static float measure_height(const mesh_anim_skeleton *skeleton, cog_box box) {
    for (uint32_t i = 0; i < skeleton->joint_count; i++) {
        const vector *rows = skeleton->rest.matrices[i].rows;
        const cog_vec3 at = {rows[0][3], rows[1][3], rows[2][3]};
        box = mesh_anim_join_boxes(&box, &(cog_box){at, at});
    }
    return fmaxf(fmaxf(box.max.x - box.min.x, box.max.y - box.min.y), box.max.z - box.min.z);
}

// The box that mesh_anim_get_motion_box gives, valid until the next is asked for.
static const kept_box *find_box(const mesh_anim_worn_skin *worn, const mesh_anim_motion *motion,
                                const mesh_anim_match *match) {
    if (2 * (kept.count + 1) > kept.capacity) move_boxes(kept.capacity ? 2 * kept.capacity : 64, nullptr);
    const void *const made_of[MADE_OF_COUNT] = {worn->skeleton, worn->skin, motion,
                                                worn->match ? worn->match->source : nullptr,
                                                match ? match->source : nullptr};
    kept_box *slot = find_slot(kept.slots, kept.capacity, made_of);
    if (!slot->made_of[0]) {
        slot->box = make_box(worn, motion, match);
        if (!motion) slot->height = measure_height(worn->skeleton, slot->box.box);
        memcpy(slot->made_of, made_of, sizeof slot->made_of);
        kept.count++;
    }
    return slot;
}

mesh_anim_worn_box mesh_anim_get_motion_box(const mesh_anim_worn_skin *worn, const mesh_anim_motion *motion,
                                            const mesh_anim_match *match) {
    return find_box(worn, motion, match)->box;
}

float mesh_anim_get_height(const mesh_anim_worn_skin *worn) {
    return find_box(worn, nullptr, nullptr)->height;
}

void mesh_anim_drop_boxes(const void *object) {
    for (uint32_t i = 0; object && i < kept.capacity; i++) {
        if (!is_made_of(&kept.slots[i], object)) continue;
        move_boxes(kept.capacity, object);
        return;
    }
}

// ---- how far a turned joint swings

// The skeleton's joint that the skin's at index follows, by itself or by those above it, or mesh_anim_no_joint.
static uint32_t find_worn_joint(const mesh_anim_worn_skin *worn, uint32_t index) {
    uint32_t joint = worn->skin->joints[index];
    if (!worn->match) return joint;
    while (joint != mesh_anim_no_joint && worn->match->joints[joint] == mesh_anim_no_joint)
        joint = worn->match->source->parents[joint];
    return joint == mesh_anim_no_joint ? joint : worn->match->joints[joint];
}

// Whether joint is above, or hangs below it.
static bool is_at_or_below(const uint32_t *parents, uint32_t joint, uint32_t above) {
    // Each joint comes after its parent.
    while (joint != mesh_anim_no_joint && joint > above) joint = parents[joint];
    return joint == above;
}

float mesh_anim_get_swing(const mesh_anim_worn_skin *worn, const mesh_anim_shown_turn *turn) {
    const mesh_anim_skeleton *skeleton = worn->skeleton;
    const mesh_anim_skin *skin = worn->skin;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    const mesh_anim_matrix *fitted = fit_to_skin(worn, skeleton->rest.matrices, arena);
    const vector *rows = skeleton->rest.matrices[turn->joint].rows;
    const cog_vec3 centre = {rows[0][3], rows[1][3], rows[2][3]};
    float farthest = 0;
    bool is_within = false; // whether the joint stands among vertices that follow it, and so in the box
    for (uint32_t i = 0; i < skin->joint_count; i++) {
        const cog_box *reach = &skin->reaches[i];
        const uint32_t joint = find_worn_joint(worn, i);
        if (!is_followed(reach) || !is_at_or_below(skeleton->parents, joint, turn->joint)) continue;
        const cog_box box = move_reach(&fitted[skin->joints[i]], reach);
        const cog_vec3 corner = {fmaxf(centre.x - box.min.x, box.max.x - centre.x),
                                 fmaxf(centre.y - box.min.y, box.max.y - centre.y),
                                 fmaxf(centre.z - box.min.z, box.max.z - centre.z)};
        farthest = fmaxf(farthest, cog_vec3_length(corner));
        is_within |= joint == turn->joint && reach->min.x <= 0 && reach->min.y <= 0 && reach->min.z <= 0 &&
                     reach->max.x >= 0 && reach->max.y >= 0 && reach->max.z >= 0;
    }
    core_api->arena_reset_to(arena, mark);
    // How far one in place of what plays turns the joint is not known without the pose: at most by half a turn.
    const float half_angle =
        turn->way == COG_JOINT_TURN_ADD ? acosf(fminf(fabsf(turn->rotation.w), 1)) : 1.5707964f;
    const float swing = 2 * farthest * sinf(half_angle * turn->weight);
    // However far it turns, the vertices stay within reach of the joint.
    return is_within ? fminf(swing, farthest) : swing;
}
