// The component registry (architecture.md, ECS, Components): once per process, ids dense in registration order, the
// built-ins first at their fixed ids. Registering is not thread-safe, so nothing here locks.

#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

typedef struct component {
    const char *name;
    uint32_t size;
} component;

// The built-ins, by id less 1. Until its struct lands, each holds the size its struct is planned at; the ticket that
// adds the struct to cog.h replaces the size with its sizeof.
static const component builtins[ECS_BUILTIN_COUNT] = {
    [COG_TRANSFORM - 1] = {"cog_transform", 40},             // position, rotation, scale
    [COG_NODE - 1] = {"cog_node", 40},                       // parent, first and last child, next and previous sibling
    [COG_VISIBILITY - 1] = {"cog_visibility", 8},            // visible, layers
    [COG_MESH - 1] = {"cog_mesh", sizeof(cog_mesh)},
    [COG_MATERIAL - 1] = {"cog_material", sizeof(cog_material)},
    [COG_CAMERA - 1] = {"cog_camera", sizeof(cog_camera)},
    [COG_LIGHT - 1] = {"cog_light", sizeof(cog_light)},
    [COG_SPRITE - 1] = {"cog_sprite", 24},                   // sprite, size, color
    [COG_TEXT - 1] = {"cog_text", 24},                       // text, color, outline color and width
    [COG_SOUND_EMITTER - 1] = {"cog_sound_emitter", sizeof(cog_voice)},
    [COG_ANIMATION_STATE - 1] = {"cog_animation_state", 48}, // two animations and their fade, as WGSL reads them
    [COG_WORLD_TRANSFORM - 1] = {"cog_world_transform", 68}, // the matrix, shown
    [COG_BOUNDS - 1] = {"cog_bounds", sizeof(cog_box)},
    [COG_SPRITE_DATA - 1] = {"cog_sprite_data", 64},         // as the sprite shader reads it
    [COG_TEXT_DATA - 1] = {"cog_text_data", 48},             // as the text shader reads it
};

// The game's, by id less ECS_BUILTIN_COUNT + 1, their names copied; kept for the life of the process.
static component *registered;
static uint32_t registered_count, registered_capacity;

static const component *component_of(cog_component id) {
    if (id == 0) return nullptr;
    if (id <= ECS_BUILTIN_COUNT) return &builtins[id - 1];
    if (id - ECS_BUILTIN_COUNT <= registered_count) return &registered[id - ECS_BUILTIN_COUNT - 1];
    return nullptr;
}

uint32_t ecs_component_count(void) {
    return ECS_BUILTIN_COUNT + registered_count;
}

uint32_t ecs_component_size(cog_component id) {
    const component *found = component_of(id);
    return found ? found->size : 0;
}

cog_component cog_component_register(const char *name, uint32_t size) {
    static const char call[] = "cog_component_register";
    if (!name || !*name) {
        cog_fail_at_call(call, "name is %s", name ? "empty" : "NULL");
        return 0;
    }
    for (cog_component id = 1; id <= ecs_component_count(); id++) {
        if (strcmp(component_of(id)->name, name) == 0) {
            cog_fail_at_call(call, "\"%s\" is registered already, as component %u", name, id);
            return 0;
        }
    }
    if (size > ECS_COMPONENT_MAX_SIZE) {
        cog_fail_at_call(call, "\"%s\"'s size %u is more than a chunk holds, %u", name, size, ECS_COMPONENT_MAX_SIZE);
        return 0;
    }
    if (registered_count == registered_capacity) {
        registered_capacity = registered_capacity ? registered_capacity * 2 : 16;
        registered = cog_realloc(registered, registered_capacity * sizeof *registered);
    }
    size_t length = strlen(name) + 1;
    registered[registered_count++] = (component){memcpy(cog_alloc(length), name, length), size};
    return ecs_component_count();
}

bool cog_component_info(cog_component id, const char **name, uint32_t *size) {
    const component *found = component_of(id);
    if (!found) {
        if (id) cog_fail_at_call("cog_component_info", "component %u is not registered", id);
        return false;
    }
    if (name) *name = found->name;
    if (size) *size = found->size;
    return true;
}
