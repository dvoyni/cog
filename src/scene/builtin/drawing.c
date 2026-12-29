// How a view's entities are drawn by number (api.md, scene; architecture.md, Scene, scene's hooks): what
// COG_SCENE_DRAW_HOOK's subscribers gave by scene_api->drawing_add, with the numbers, kept with the scene until the
// next view's, the last given each entity standing. render.c takes them and draws by them.

#include "scene/builtin/scene.h"
#include "cog.h"
#include "core/api.h"

#include <string.h>

void scene_drawing_list_begin(scene_drawing_list *drawings, uint32_t slot_count) {
    drawings->count = drawings->number_count = 0;
    drawings->slot_count = slot_count;
}

void scene_drawing_list_free(scene_drawing_list *drawings) {
    core_api->free(drawings->items);
    core_api->free(drawings->numbers);
    core_api->free(drawings->by_slot);
}

// The drawing of the entity at slot, a new one where it has none yet. The view's first makes the list by slot, so a
// view given none pays nothing for it.
static scene_drawing *find_or_add(scene_drawing_list *drawings, uint32_t slot) {
    if (!drawings->count) {
        if (drawings->slot_count > drawings->slot_capacity) {
            drawings->slot_capacity = drawings->slot_count;
            core_api->free(drawings->by_slot);
            drawings->by_slot = core_api->alloc(drawings->slot_capacity * sizeof *drawings->by_slot);
        }
        memset(drawings->by_slot, 0, drawings->slot_count * sizeof *drawings->by_slot);
    }
    uint32_t *number = &drawings->by_slot[slot];
    if (!*number) {
        if (drawings->count == drawings->capacity) {
            drawings->capacity = drawings->capacity ? drawings->capacity * 2 : 16;
            drawings->items = core_api->realloc(drawings->items, drawings->capacity * sizeof *drawings->items);
        }
        *number = ++drawings->count;
    }
    return &drawings->items[*number - 1];
}

// Room for count numbers more, giving where they begin.
static uint32_t take_numbers(scene_drawing_list *drawings, uint32_t count) {
    uint32_t first = drawings->number_count, end = first + count;
    if (end > drawings->number_capacity) {
        uint32_t doubled = drawings->number_capacity * 2;
        drawings->number_capacity = end > doubled ? end : doubled;
        drawings->numbers =
            core_api->realloc(drawings->numbers, drawings->number_capacity * sizeof *drawings->numbers);
    }
    drawings->number_count = end;
    return first;
}

uint32_t *scene_drawing_list_add(scene_drawing_list *drawings, uint32_t slot, uint32_t node, cog_mesh mesh,
                                 uint32_t count) {
    uint32_t first = take_numbers(drawings, count);
    *find_or_add(drawings, slot) = (scene_drawing){.mesh = mesh, .count = count, .first_number = first, .node = node};
    return count ? &drawings->numbers[first] : nullptr;
}
