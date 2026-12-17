// The component registry (architecture.md, ECS, Components): once per process, ids dense from 1 in registration
// order. Registering is not thread-safe, so nothing here locks.

#include "core/core.h"
#include "ecs/ecs.h"

#include <string.h>

typedef struct component {
    const char *name;
    uint32_t size;
} component;

// By id less 1, their names copied; kept for the life of the process. The first ones, and their names while they fit,
// sit in static storage, so a module's constructor can register its components before main() without allocating,
// which would keep the game's cog_set_allocator from coming first.
static component first_components[32];
static char first_names[1024];
static size_t first_names_used;
static component *registered = first_components;
static uint32_t registered_count, registered_capacity = sizeof first_components / sizeof *first_components;

static const component *component_of(cog_component id) {
    return id && id <= registered_count ? &registered[id - 1] : nullptr;
}

uint32_t ecs_component_count(void) {
    return registered_count;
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
        registered_capacity *= 2;
        if (registered == first_components)
            registered = memcpy(cog_alloc(registered_capacity * sizeof *registered), first_components,
                                sizeof first_components);
        else
            registered = cog_realloc(registered, registered_capacity * sizeof *registered);
    }
    size_t length = strlen(name) + 1;
    char *copy;
    if (length <= sizeof first_names - first_names_used) {
        copy = first_names + first_names_used;
        first_names_used += length;
    } else {
        copy = cog_alloc(length);
    }
    registered[registered_count++] = (component){memcpy(copy, name, length), size};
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
