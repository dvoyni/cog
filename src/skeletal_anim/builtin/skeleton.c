// Skeletons (architecture.md, Skeletal animation, A character): a resource holding its joints' names, parents and rest
// pose in CPU memory, READY at its create, from any thread.
//
// Its desc's joints come in any order. The skeleton's come each after its parent, so that a pose is worked out in one
// walk over them, and its rest pose is worked out once, as it is made, so a character that plays nothing costs nothing.
//
// A skeleton is freed on the main thread, at step 2 of the frame after its destroy, so whoever reads it keeps it until
// the frame ends.

#include "platform/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef skeletal_anim_named_joint named_joint;

// ---- the resource

static void free_queued(void *data) {
    skeletal_anim_skeleton *skeleton = *(skeletal_anim_skeleton **)data;
    skeletal_anim_drop_boxes(skeleton);
    skeletal_anim_drop_matches(skeleton);
    core_api->free(skeleton);
}

static void destroy(void *object) {
    skeletal_anim_tell_resource_changed();
    platform_api->loop_queue(free_queued, &object, sizeof object);
}

static const cog_resource_type skeleton_type = {.name = "skeleton", .destroy = destroy};

cog_skeleton skeletal_anim_skeleton_get(const char *id) {
    return (cog_skeleton){core_api->resource_get(id, &skeleton_type, "skeletal_anim_api->skeleton_get", nullptr).id};
}

void skeletal_anim_skeleton_destroy(cog_skeleton skeleton) {
    core_api->resource_destroy(skeleton.id, &skeleton_type, "skeletal_anim_api->skeleton_destroy");
}

const skeletal_anim_skeleton *skeletal_anim_read_skeleton_state(cog_skeleton skeleton, const char *call,
                                                                cog_resource_state *state,
                                                                char why[COG_RESOURCE_WHY_SIZE]) {
    const skeletal_anim_skeleton *object = core_api->resource_object_why(skeleton.id, &skeleton_type, call, state, why);
    return *state == COG_RESOURCE_READY ? object : nullptr;
}

const skeletal_anim_skeleton *skeletal_anim_read_skeleton(cog_skeleton skeleton, const char *call) {
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    const skeletal_anim_skeleton *object = skeletal_anim_read_skeleton_state(skeleton, call, &state, why);
    if (state == COG_RESOURCE_FAILED && why[0]) core_api->fail_at_call(call, "%s", why);
    return object;
}

// ---- joints by their names

static int compare_names(const void *a, const void *b) {
    return strcmp(((const named_joint *)a)->name, ((const named_joint *)b)->name);
}

static uint32_t find_joint(const named_joint *names, uint32_t count, const char *name) {
    const named_joint key = {.name = name};
    const named_joint *found = bsearch(&key, names, count, sizeof *names, compare_names);
    return found ? found->joint : skeletal_anim_no_joint;
}

uint32_t skeletal_anim_find_joint(const skeletal_anim_skeleton *skeleton, const char *name) {
    return find_joint(skeleton->names, skeleton->joint_count, name);
}

// ---- making one

// What a desc's joints come to while one is made, each array by their places in the desc but for names and order.
typedef struct making {
    const char *call;
    const cog_joint *joints;
    uint32_t count;
    named_joint *names; // by name, each with its place in the desc
    uint32_t *parents;
    uint32_t *order;     // the places in the desc in the skeleton's order
    uint32_t *positions; // in the skeleton's order, skeletal_anim_no_joint until it has one
} making;

// Fills names, failing the call for a joint with no name and for two of one name.
static bool sort_names(making *made) {
    for (uint32_t i = 0; i < made->count; i++) {
        const char *name = made->joints[i].name;
        if (!name || !*name) {
            core_api->fail_at_call(made->call, "joints[%" PRIu32 "] has no name", i);
            return false;
        }
        made->names[i] = (named_joint){name, i};
    }
    qsort(made->names, made->count, sizeof *made->names, compare_names);
    for (uint32_t i = 1; i < made->count; i++) {
        if (strcmp(made->names[i - 1].name, made->names[i].name) != 0) continue;
        core_api->fail_at_call(made->call, "two joints are named \"%s\"", made->names[i].name);
        return false;
    }
    return true;
}

// Fills parents, failing the call for one that is no joint.
static bool find_parents(making *made) {
    for (uint32_t i = 0; i < made->count; i++) {
        const cog_joint *joint = &made->joints[i];
        made->parents[i] = joint->parent ? find_joint(made->names, made->count, joint->parent) : skeletal_anim_no_joint;
        if (!joint->parent || made->parents[i] != skeletal_anim_no_joint) continue;
        core_api->fail_at_call(made->call, "the parent of joint \"%s\", \"%s\", is no joint of the skeleton",
                               joint->name, joint->parent);
        return false;
    }
    return true;
}

// Fails the call for the ring of parents that the joint at first is in, naming its joints, as many as fit.
static void fail_ring(const making *made, uint32_t first) {
    char ring[256];
    size_t length = 0;
    uint32_t joint = first;
    do {
        joint = made->parents[joint];
        const char *name = made->joints[joint].name;
        const size_t room = sizeof ring - sizeof ", ...";
        if (length + strlen(name) + sizeof " from \"\"" > room) {
            snprintf(ring + length, sizeof ring - length, ", ...");
            break;
        }
        length += (size_t)snprintf(ring + length, sizeof ring - length, " from \"%s\"", name);
    } while (joint != first);
    core_api->fail_at_call(made->call, "joints hang in a ring: \"%s\"%s", made->joints[first].name, ring);
}

// Fills order and positions, each joint after its parent and otherwise as the desc has them, failing the call for a
// ring of parents.
static bool sort_joints(making *made, uint32_t *chain) {
    for (uint32_t i = 0; i < made->count; i++) made->positions[i] = skeletal_anim_no_joint;
    uint32_t placed = 0;
    for (uint32_t i = 0; i < made->count; i++) {
        // The joint and those above it that have no position yet, which then get theirs from the top down.
        uint32_t length = 0, joint = i;
        while (joint != skeletal_anim_no_joint && made->positions[joint] == skeletal_anim_no_joint) {
            if (length == made->count) { // more than there are, so it goes round, and has reached the ring
                fail_ring(made, joint);
                return false;
            }
            chain[length++] = joint;
            joint = made->parents[joint];
        }
        while (length) {
            const uint32_t next = chain[--length];
            made->order[placed] = next;
            made->positions[next] = placed++;
        }
    }
    return true;
}

// Puts rest into the lane of a group, its rotation made 1 long, one of zeros turning nothing.
static void put_place(skeletal_anim_places *group, uint32_t lane, const cog_transform *rest) {
    const cog_quat rotation = skeletal_anim_make_unit(rest->rotation);
    group->rotation[0][lane] = rotation.x;
    group->rotation[1][lane] = rotation.y;
    group->rotation[2][lane] = rotation.z;
    group->rotation[3][lane] = rotation.w;
    group->position[0][lane] = rest->position.x;
    group->position[1][lane] = rest->position.y;
    group->position[2][lane] = rest->position.z;
    group->scale[0][lane] = rest->scale.x;
    group->scale[1][lane] = rest->scale.y;
    group->scale[2][lane] = rest->scale.z;
}

// The skeleton, in one block with all it points to: those of vectors first, which their alignment asks for, and the
// characters of the names last.
static skeletal_anim_skeleton *build_skeleton(const making *made) {
    const uint32_t count = made->count, groups = (count + 3) / 4;
    size_t text_size = 0;
    for (uint32_t i = 0; i < count; i++) text_size += strlen(made->joints[i].name) + 1;
    typedef struct block {
        skeletal_anim_skeleton skeleton;
        alignas(skeletal_anim_places) unsigned char data[];
    } block;
    block *whole = core_api->alloc(sizeof *whole + groups * sizeof(skeletal_anim_places) +
                                   count * (sizeof(skeletal_anim_matrix) + sizeof(named_joint) + sizeof(uint32_t)) +
                                   text_size);
    skeletal_anim_places *places = (skeletal_anim_places *)whole->data;
    skeletal_anim_matrix *matrices = (skeletal_anim_matrix *)(places + groups);
    named_joint *names = (named_joint *)(matrices + count);
    uint32_t *parents = (uint32_t *)(names + count);
    char *text = (char *)(parents + count);

    static const cog_transform unmoved = {.rotation = {0, 0, 0, 1}, .scale = {1, 1, 1}};
    for (uint32_t i = 0; i < groups * 4; i++)
        put_place(&places[i / 4], i % 4, i < count ? &made->joints[made->order[i]].rest : &unmoved);
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t parent = made->parents[made->order[i]];
        parents[i] = parent == skeletal_anim_no_joint ? parent : made->positions[parent];
        const size_t size = strlen(made->names[i].name) + 1;
        names[i] = (named_joint){memcpy(text, made->names[i].name, size), made->positions[made->names[i].joint]};
        text += size;
    }
    skeletal_anim_work_out_matrices(parents, count, places, matrices);
    whole->skeleton = (skeletal_anim_skeleton){count, parents, names, {places, matrices}, nullptr};
    return &whole->skeleton;
}

cog_skeleton skeletal_anim_skeleton_create(cog_resource res, const cog_skeleton_desc *desc) {
    static const char call[] = "skeletal_anim_api->skeleton_create";
    if (!res.id) return (cog_skeleton){};
    if (!desc || !desc->joints || !desc->joint_count) {
        core_api->fail_at_call(call, "desc has no joint");
        return (cog_skeleton){};
    }
    const uint32_t count = desc->joint_count;
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    making made = {
        .call = call,
        .joints = desc->joints,
        .count = count,
        .names = COG_ARENA_ALLOC_ARRAY(arena, named_joint, count),
        .parents = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count),
        .order = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count),
        .positions = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count),
    };
    uint32_t *chain = COG_ARENA_ALLOC_ARRAY(arena, uint32_t, count);
    cog_skeleton skeleton = {};
    if (sort_names(&made) && find_parents(&made) && sort_joints(&made, chain)) {
        skeleton.id = core_api->resource_put(res, &skeleton_type, build_skeleton(&made), COG_RESOURCE_READY, call);
        skeletal_anim_tell_resource_changed();
    }
    core_api->arena_reset_to(arena, mark);
    return skeleton;
}
