// Skins (architecture.md, Skeletal animation, Skins): a resource holding what ties a mesh's vertices to the joints of
// the skeleton it was made for, in the CPU's memory, made from any thread, READY once its skeleton is.
//
// Its desc is copied into one block, the joints' names too, by which the joints are found once the skeleton is there:
// while it loads, the skin asks again at each frame. It is freed on the main thread, at step 2 of a frame after its
// destroy, so whoever reads it keeps it until the frame ends.

#include "platform/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <string.h>

typedef struct skin_resource {
    skeletal_anim_skin skin;
    uint32_t *joints;  // skin's, filled once its skeleton is there
    const char *names; // of the joints, one after another, each with its end
    uint64_t handle;
    uint32_t holds; // atomically: the resource's, and its making's until that is over
    bool destroyed; // atomically
} skin_resource;

static void free_queued(void *data) {
    skin_resource *resource = *(skin_resource **)data;
    skeletal_anim_drop_boxes(&resource->skin);
    core_api->free(resource);
}

static void let_go(skin_resource *resource) {
    if (__atomic_sub_fetch(&resource->holds, 1, __ATOMIC_ACQ_REL)) return;
    platform_api->loop_queue(free_queued, &resource, sizeof resource);
}

static void destroy(void *object) {
    skin_resource *resource = object;
    __atomic_store_n(&resource->destroyed, true, __ATOMIC_RELEASE);
    skeletal_anim_tell_resource_changed();
    let_go(resource);
}

static const cog_resource_type skin_type = {.name = "skin", .destroy = destroy};

cog_skin skeletal_anim_skin_get(const char *id) {
    return (cog_skin){core_api->resource_get(id, &skin_type, "skeletal_anim_api->skin_get", nullptr).id};
}

void skeletal_anim_skin_destroy(cog_skin skin) {
    core_api->resource_destroy(skin.id, &skin_type, "skeletal_anim_api->skin_destroy");
}

const skeletal_anim_skin *skeletal_anim_read_skin(cog_skin skin, const char *call) {
    cog_resource_state state;
    const skin_resource *resource = core_api->resource_object(skin.id, &skin_type, call, &state, nullptr);
    return state == COG_RESOURCE_READY ? &resource->skin : nullptr;
}

// ---- making one

// Makes resource READY on skeleton, or FAILED: with skeleton, which is then NULL, or for a joint it has not.
static void finish(skin_resource *resource, const skeletal_anim_skeleton *skeleton) {
    if (__atomic_load_n(&resource->destroyed, __ATOMIC_ACQUIRE)) return;
    if (!skeleton) {
        core_api->resource_failed(resource->handle, resource, "its skeleton failed");
        return;
    }
    const char *name = resource->names;
    for (uint32_t i = 0; i < resource->skin.joint_count; i++, name += strlen(name) + 1) {
        resource->joints[i] = skeletal_anim_find_joint(skeleton, name);
        if (resource->joints[i] != skeletal_anim_no_joint) continue;
        core_api->resource_failed(resource->handle, resource, "its skeleton has no joint \"%s\"", name);
        return;
    }
    core_api->resource_ready(resource->handle, resource);
    skeletal_anim_tell_resource_changed();
}

// The queued making: tries again at the next frame while the skeleton loads, then lets go of its hold.
static void finish_queued(void *data) {
    skin_resource *resource = *(skin_resource **)data;
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    const skeletal_anim_skeleton *skeleton =
        skeletal_anim_read_skeleton_state(resource->skin.skeleton, nullptr, &state, why);
    if (state == COG_RESOURCE_PENDING && !__atomic_load_n(&resource->destroyed, __ATOMIC_ACQUIRE)) {
        platform_api->loop_queue(finish_queued, &resource, sizeof resource);
        return;
    }
    finish(resource, skeleton);
    let_go(resource);
}

// Whether desc describes a skin, failing the call with why if not.
static bool check_desc(const cog_skin_desc *desc, const char *call) {
    const char *problem = !desc                                 ? "desc is NULL"
                          : !desc->skeleton.id                  ? "desc->skeleton is 0"
                          : !desc->joints || !desc->joint_count ? "desc has no joint"
                                                                : nullptr;
    if (problem) {
        core_api->fail_at_call(call, "%s", problem);
        return false;
    }
    for (uint32_t i = 0; i < desc->joint_count; i++) {
        const char *name = desc->joints[i].name;
        if (name && *name) continue;
        core_api->fail_at_call(call, "joints[%" PRIu32 "] has no name", i);
        return false;
    }
    return true;
}

// The skin, its joints not found yet, in one block with all it points to: the vectors first, which their alignment asks
// for, and the characters of the names last.
static skin_resource *copy_desc(const cog_skin_desc *desc) {
    const uint32_t count = desc->joint_count;
    size_t text_size = 0;
    for (uint32_t i = 0; i < count; i++) text_size += strlen(desc->joints[i].name) + 1;
    typedef struct block {
        skin_resource resource;
        alignas(skeletal_anim_matrix) unsigned char data[];
    } block;
    block *whole = core_api->alloc(sizeof *whole +
                                   count * (sizeof(skeletal_anim_matrix) + sizeof(cog_box) + sizeof(uint32_t)) +
                                   text_size);
    skeletal_anim_matrix *inverse_binds = (skeletal_anim_matrix *)whole->data;
    cog_box *reaches = (cog_box *)(inverse_binds + count);
    uint32_t *joints = (uint32_t *)(reaches + count);
    char *names = (char *)(joints + count), *name = names;
    for (uint32_t i = 0; i < count; i++) {
        const cog_skin_joint *joint = &desc->joints[i];
        for (int row = 0; row < 3; row++)
            for (int column = 0; column < 4; column++)
                inverse_binds[i].rows[row][column] = joint->inverse_bind.m[column * 4 + row];
        reaches[i] = joint->reach;
        const size_t size = strlen(joint->name) + 1;
        memcpy(name, joint->name, size);
        name += size;
    }
    whole->resource = (skin_resource){
        .skin = {desc->skeleton, count, joints, inverse_binds, reaches}, .joints = joints, .names = names};
    return &whole->resource;
}

cog_skin skeletal_anim_skin_create(cog_resource res, const cog_skin_desc *desc) {
    static const char call[] = "skeletal_anim_api->skin_create";
    if (!res.id || !check_desc(desc, call)) return (cog_skin){};
    // why is empty for a FAILED skeleton only where the read failed call itself: a stale one or another type's.
    char why[COG_RESOURCE_WHY_SIZE];
    cog_resource_state state;
    const skeletal_anim_skeleton *skeleton = skeletal_anim_read_skeleton_state(desc->skeleton, call, &state, why);
    if (state == COG_RESOURCE_FAILED && !why[0]) return (cog_skin){};
    skin_resource *resource = copy_desc(desc);
    resource->handle = res.id;
    resource->holds = 2;
    // Refused or dropped, resource was destroyed, and its making only lets go of it.
    const uint64_t handle = core_api->resource_put(res, &skin_type, resource, COG_RESOURCE_PENDING, call);
    if (state == COG_RESOURCE_PENDING) {
        platform_api->loop_queue(finish_queued, &resource, sizeof resource);
    } else {
        finish(resource, skeleton);
        let_go(resource);
    }
    return (cog_skin){handle};
}
