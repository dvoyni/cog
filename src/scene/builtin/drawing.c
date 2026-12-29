// How a view's entities are drawn by number (api.md, scene; architecture.md, Scene, scene's hooks): what
// COG_SCENE_DRAW_HOOK's subscribers gave by scene_api->drawing_add, with the numbers, kept with the scene until the
// next view's, the last given each entity standing; and the bindings and flags given with them, copied, until the next
// prepare. render.c takes them and draws by them.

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
    if (drawings->given) core_api->arena_destroy(drawings->given);
}

void scene_drawing_list_drop_given(scene_drawing_list *drawings) {
    if (drawings->given) core_api->arena_reset(drawings->given);
}

// Whether the shader reflected, or any for NULL, tests flag.
static bool is_tested(const cog_wgsl_reflection *reflection, const char *flag) {
    if (!reflection) return true;
    for (uint32_t i = 0; i < reflection->flag_count; i++)
        if (!reflection->flags[i].has_value && strcmp(reflection->flags[i].name, flag) == 0) return true;
    return false;
}

// drawing's flags that the shader reflected tests, in arena.
static scene_flag_names copy_flags(cog_arena *arena, const cog_scene_drawing *drawing,
                                   const cog_wgsl_reflection *reflection) {
    size_t room = 0;
    for (uint32_t i = 0; i < drawing->flag_count; i++) room += strlen(drawing->flags[i]) + 1;
    if (!room) return (scene_flag_names){};
    char *text = core_api->arena_alloc(arena, room, 1);
    size_t size = 0;
    // Each time the next in order after the last, as they are few.
    for (const char *last = "";;) {
        const char *next = nullptr;
        for (uint32_t i = 0; i < drawing->flag_count; i++) {
            const char *flag = drawing->flags[i];
            if (strcmp(flag, last) > 0 && (!next || strcmp(flag, next) < 0)) next = flag;
        }
        if (!next) return (scene_flag_names){text, size};
        last = next;
        if (!is_tested(reflection, next)) continue;
        const size_t length = strlen(next) + 1;
        memcpy(text + size, next, length);
        size += length;
    }
}

const scene_given *scene_drawing_list_keep_given(scene_drawing_list *drawings, const cog_scene_drawing *drawing,
                                                 const cog_wgsl_reflection *reflection) {
    if (!drawing->binding_count && !drawing->flag_count) return nullptr;
    if (!drawings->given) drawings->given = core_api->arena_create(16 * 1024);
    cog_arena *arena = drawings->given;
    const scene_flag_names flags = copy_flags(arena, drawing, reflection);
    if (!drawing->binding_count && !flags.size) return nullptr;
    cog_gfx_bind *bindings = COG_ARENA_ALLOC_ARRAY(arena, cog_gfx_bind, drawing->binding_count);
    for (uint32_t i = 0; i < drawing->binding_count; i++) {
        bindings[i] = drawing->bindings[i];
        cog_bytes *data = &bindings[i].data;
        if (data->size) data->ptr = memcpy(core_api->arena_alloc(arena, data->size, 16), data->ptr, data->size);
    }
    scene_given *given = COG_ARENA_ALLOC_ARRAY(arena, scene_given, 1);
    *given = (scene_given){bindings, drawing->binding_count, flags};
    return given;
}

static int compare_bytes(const void *a, size_t a_size, const void *b, size_t b_size) {
    if (a_size != b_size) return a_size < b_size ? -1 : 1;
    return a_size ? memcmp(a, b, a_size) : 0;
}

static int compare_bindings(const cog_gfx_bind *a, const cog_gfx_bind *b) {
    int order = scene_compare_numbers(a->texture.id, b->texture.id);
    if (!order) order = scene_compare_numbers(a->buffer.id, b->buffer.id);
    if (!order) order = scene_compare_numbers(a->offset, b->offset);
    if (!order) order = scene_compare_numbers(a->size, b->size);
    if (!order) order = scene_compare_numbers(a->sampler.id, b->sampler.id);
    return order ? order : compare_bytes(a->data.ptr, a->data.size, b->data.ptr, b->data.size);
}

int scene_given_compare(const scene_given *a, const scene_given *b) {
    if (a == b) return 0;
    if (!a || !b) return a ? 1 : -1;
    int order = scene_compare_numbers(a->binding_count, b->binding_count);
    for (uint32_t i = 0; i < a->binding_count && !order; i++)
        order = compare_bindings(&a->bindings[i], &b->bindings[i]);
    return order ? order : compare_bytes(a->flags.text, a->flags.size, b->flags.text, b->flags.size);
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

uint32_t *scene_drawing_list_add(scene_drawing_list *drawings, uint32_t slot, scene_drawing drawing) {
    drawing.first_number = take_numbers(drawings, drawing.count);
    *find_or_add(drawings, slot) = drawing;
    return drawing.count ? &drawings->numbers[drawing.first_number] : nullptr;
}
