// Strings of the entity's own (architecture.md, ECS, Described components): what a component's COG_FIELD_STRING_COPY
// fields point at. Each belongs to the one value that points at it: a command's from its recording, a row's from the
// drain that puts the value there, or a prefab's. A value moved takes its strings along; one copied gets its own by
// ecs_own_strings_copy, and one that goes frees them by ecs_own_strings_free.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <string.h>

static char *copy_text(char *text) {
    if (!text) return nullptr;
    size_t size = strlen(text) + 1;
    return memcpy(core_api->alloc(size), text, size);
}

void ecs_string_set(char **string, const char *text) {
    char *old = *string;
    *string = copy_text((char *)text); // before old goes, which text may be a part of
    core_api->free(old);
}

static char *free_text(char *text) {
    core_api->free(text);
    return nullptr;
}

static char *forget_text(char *) {
    return nullptr;
}

// Puts what change gives for each own string of count values of component in its place.
static void change_own_strings(cog_component component, uint8_t *values, uint32_t count, char *(*change)(char *text)) {
    uint32_t string_count, size = ecs_component_size(component);
    const ecs_field_item *strings = ecs_component_get_items(component, ECS_LISTED_OWN_STRINGS, &string_count);
    for (uint32_t i = 0; i < string_count; i++) {
        uint8_t *at = values + strings[i].offset;
        for (uint32_t row = 0; row < count; row++, at += size) {
            char *text;
            memcpy(&text, at, sizeof text);
            text = change(text);
            memcpy(at, &text, sizeof text);
        }
    }
}

void ecs_own_strings_copy(cog_component component, uint8_t *values, uint32_t count) {
    change_own_strings(component, values, count, copy_text);
}

void ecs_own_strings_free(cog_component component, uint8_t *values, uint32_t count) {
    change_own_strings(component, values, count, free_text);
}

void ecs_own_strings_clear(cog_component component, uint8_t *value) {
    change_own_strings(component, value, 1, forget_text);
}

void ecs_table_free_own_strings(const ecs_table *table, ecs_chunk *chunk, uint32_t first, uint32_t count,
                                const ecs_table *target) {
    for (uint32_t i = 0; i < table->layout.component_count; i++) {
        cog_component component = table->layout.components[i];
        if (!ecs_component_has_own_strings(component)) continue;
        if (target && ecs_column_of(target, component) != UINT32_MAX) continue;
        uint8_t *column = (uint8_t *)chunk + table->layout.offsets[i];
        ecs_own_strings_free(component, column + (size_t)first * table->layout.sizes[i], count);
    }
}
