// The poses kept (architecture.md, Skeletal animation, When a pose is made): one for each character that was asked for
// while it played, found by its world and its entity's index, so the next entity of that index takes its place over.
// Those of entities and worlds that are gone go too once the table is full, before it grows, so it holds no more than
// a few times the characters there are.
//
// A pose stays where it is while its character lives. Only the table is locked: what a pose holds is for the one thread
// that prepares its character's, and then for the one that works it out.

#include "ecs/api.h"
#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <stddef.h>

typedef struct slot {
    uint64_t world;
    cog_entity entity;
    skeletal_anim_kept_pose *kept; // NULL = a free slot
} slot;

static struct {
    cog_mutex lock;
    slot *slots;
    uint32_t capacity; // a power of 2, or 0
    uint32_t count;    // at most half of capacity
} table;

// The slot of slots that holds world's entity of that index, or the free one it would take.
static slot *find_slot(slot *slots, uint32_t capacity, uint64_t world, uint32_t index) {
    const uint64_t mixed = (world * 0x9e3779b97f4a7c15u ^ index) * 0xbf58476d1ce4e5b9u;
    uint32_t at = (uint32_t)(mixed >> 32) & (capacity - 1);
    while (slots[at].kept && (slots[at].world != world || slots[at].entity.index != index))
        at = (at + 1) & (capacity - 1);
    return &slots[at];
}

static bool is_alive(const slot *held) {
    const cog_world_head *world = ecs_api->world_head((cog_world){held->world}, nullptr);
    return world && cog_world_record(world, held->entity);
}

// Frees the poses of what is gone, and leaves room for the others and as many again.
static void make_room(void) {
    uint32_t alive_count = 0, capacity = 64;
    for (uint32_t i = 0; i < table.capacity; i++) {
        slot *held = &table.slots[i];
        if (!held->kept) continue;
        if (is_alive(held)) {
            alive_count++;
        } else {
            core_api->free(held->kept);
            held->kept = nullptr;
        }
    }
    while (capacity < 4 * alive_count) capacity *= 2;
    slot *slots = core_api->alloc_zero(capacity * sizeof *slots);
    for (uint32_t i = 0; i < table.capacity; i++) {
        const slot *held = &table.slots[i];
        if (held->kept) *find_slot(slots, capacity, held->world, held->entity.index) = *held;
    }
    core_api->free(table.slots);
    table.slots = slots;
    table.capacity = capacity;
    table.count = alive_count;
}

// A pose with room for joint_count joints, worked out of nothing yet, in one block.
static skeletal_anim_kept_pose *make_pose(uint32_t joint_count) {
    typedef struct block {
        skeletal_anim_kept_pose kept;
        alignas(skeletal_anim_places) unsigned char data[];
    } block;
    const uint32_t group_count = (joint_count + 3) / 4;
    block *whole = core_api->alloc(sizeof *whole + group_count * sizeof(skeletal_anim_places) +
                                   joint_count * sizeof(skeletal_anim_matrix));
    skeletal_anim_places *places = (skeletal_anim_places *)whole->data;
    whole->kept = (skeletal_anim_kept_pose){
        .joint_count = joint_count, .places = places, .matrices = (skeletal_anim_matrix *)(places + group_count)};
    return &whole->kept;
}

skeletal_anim_kept_pose *skeletal_anim_get_kept_pose(cog_world world, cog_entity entity, uint32_t joint_count) {
    core_api->mutex_lock(&table.lock);
    if (2 * (table.count + 1) > table.capacity) make_room();
    slot *held = find_slot(table.slots, table.capacity, world.id, entity.index);
    if (!held->kept) table.count++;
    if (!held->kept || held->kept->joint_count != joint_count) {
        core_api->free(held->kept);
        held->kept = make_pose(joint_count);
    } else if (held->entity.generation != entity.generation) {
        held->kept->skeleton = nullptr; // another character's
    }
    held->world = world.id;
    held->entity = entity;
    skeletal_anim_kept_pose *kept = held->kept;
    core_api->mutex_unlock(&table.lock);
    return kept;
}
