// The boxes that are made once and kept, a skin's (skin_box.c) and the growths of meshes with morph targets
// (morph_box.c). Each is found by the objects it was made of, and goes just before any of them is freed. All of it is
// for the main thread alone, on which a scene is updated and a resource freed.

#include "mesh_anim/builtin/mesh_anim.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

static struct {
    mesh_anim_kept_box *slots;
    uint32_t capacity; // a power of 2, or 0
    uint32_t count;    // at most half of capacity
} kept;

// The slot of slots with the box made of made_of, or the free one it would take.
static mesh_anim_kept_box *find_slot(mesh_anim_kept_box *slots, uint32_t capacity,
                                     const void *const made_of[mesh_anim_made_of_count]) {
    uint64_t mixed = 0;
    for (uint32_t i = 0; i < mesh_anim_made_of_count; i++)
        mixed = (mixed ^ (uintptr_t)made_of[i]) * 0x9e3779b97f4a7c15u;
    uint32_t at = (uint32_t)(mixed >> 32) & (capacity - 1);
    while (slots[at].made_of[0] && memcmp(slots[at].made_of, made_of, sizeof slots[at].made_of) != 0)
        at = (at + 1) & (capacity - 1);
    return &slots[at];
}

static bool is_made_of(const mesh_anim_kept_box *box, const void *object) {
    for (uint32_t i = 0; i < mesh_anim_made_of_count; i++)
        if (box->made_of[i] == object) return true;
    return false;
}

// Moves the boxes into capacity slots, but for those made of gone, NULL for none.
static void move_boxes(uint32_t capacity, const void *gone) {
    mesh_anim_kept_box *slots = core_api->alloc_zero(capacity * sizeof *slots);
    kept.count = 0;
    for (uint32_t i = 0; i < kept.capacity; i++) {
        const mesh_anim_kept_box *box = &kept.slots[i];
        if (!box->made_of[0] || (gone && is_made_of(box, gone))) continue;
        *find_slot(slots, capacity, box->made_of) = *box;
        kept.count++;
    }
    core_api->free(kept.slots);
    kept.slots = slots;
    kept.capacity = capacity;
}

mesh_anim_kept_box *mesh_anim_keep_box(const void *const made_of[mesh_anim_made_of_count], bool *is_new) {
    if (2 * (kept.count + 1) > kept.capacity) move_boxes(kept.capacity ? 2 * kept.capacity : 64, nullptr);
    mesh_anim_kept_box *slot = find_slot(kept.slots, kept.capacity, made_of);
    *is_new = !slot->made_of[0];
    if (!*is_new) return slot;
    memcpy(slot->made_of, made_of, sizeof slot->made_of);
    kept.count++;
    return slot;
}

void mesh_anim_drop_boxes(const void *object) {
    for (uint32_t i = 0; object && i < kept.capacity; i++) {
        if (!is_made_of(&kept.slots[i], object)) continue;
        move_boxes(kept.capacity, object);
        return;
    }
}
