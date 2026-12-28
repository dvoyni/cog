// Parts of the body (architecture.md, Skeletal animation, What plays): a joint and all below it, on which motions play
// apart from the rest. What shows is put in the order of its parts, each of which shares out its own weights, and a
// part's joints are put over the pose of what plays below it. It keeps nothing.

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <string.h>

bool skeletal_anim_is_same_body_part(const char *a, const char *b) {
    return a == b || (a && b && strcmp(a, b) == 0);
}

// Whether what plays on body part a lies below what plays on b: the whole body below all, and the others by their
// joints, each of which comes after those above it.
static bool is_body_part_before(uint32_t a, uint32_t b) {
    return a != b && (a == skeletal_anim_no_joint || (b != skeletal_anim_no_joint && a < b));
}

uint32_t skeletal_anim_count_layer(const skeletal_anim_showing *showing, uint32_t count) {
    uint32_t layer_count = 0;
    while (layer_count < count && showing[layer_count].body_part == showing->body_part) layer_count++;
    return layer_count;
}

uint32_t skeletal_anim_share_weights(skeletal_anim_showing *showing, uint32_t count) {
    for (uint32_t i = 1; i < count; i++) {
        const skeletal_anim_showing moved = showing[i];
        uint32_t at = i;
        for (; at > 0 && is_body_part_before(moved.body_part, showing[at - 1].body_part); at--)
            showing[at] = showing[at - 1];
        showing[at] = moved;
    }
    uint32_t shown_count = 0;
    for (uint32_t first = 0, end; first < count; first = end) {
        end = first + skeletal_anim_count_layer(&showing[first], count - first);
        const uint32_t first_shown = shown_count;
        float total_weight = 0, shown_weight = 0;
        for (uint32_t i = first; i < end; i++) {
            total_weight += showing[i].weight;
            if (!showing[i].motion) continue;
            shown_weight += showing[i].weight;
            showing[shown_count++] = showing[i];
        }
        for (uint32_t i = first_shown; i < shown_count; i++)
            showing[i].weight *= fminf(total_weight, 1) / shown_weight;
    }
    return shown_count;
}

void skeletal_anim_put_body_part(const uint32_t *parents, uint32_t joint_count, uint32_t body_part,
                                 const skeletal_anim_places *from, skeletal_anim_places *places) {
    cog_arena *arena = core_api->get_thread_arena();
    const size_t mark = core_api->arena_mark(arena);
    bool *is_in_part = COG_ARENA_ALLOC_ARRAY(arena, bool, joint_count);
    for (uint32_t joint = body_part; joint < joint_count; joint++) {
        const uint32_t parent = parents[joint];
        // One whose parent stands before the part's own joint is not below it.
        is_in_part[joint] = joint == body_part ||
                            (parent != skeletal_anim_no_joint && parent >= body_part && is_in_part[parent]);
        if (!is_in_part[joint]) continue;
        const skeletal_anim_places *given = &from[joint / 4];
        skeletal_anim_places *group = &places[joint / 4];
        const uint32_t lane = joint % 4;
        for (int i = 0; i < 4; i++) group->rotation[i][lane] = given->rotation[i][lane];
        for (int i = 0; i < 3; i++) group->position[i][lane] = given->position[i][lane];
        for (int i = 0; i < 3; i++) group->scale[i][lane] = given->scale[i][lane];
    }
    core_api->arena_reset_to(arena, mark);
}
