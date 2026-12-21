// The component registry (architecture.md, ECS, Components): once per process, ids dense from 1 in registration
// order. Registering is not thread-safe, so nothing here locks.

#include "ecs/builtin/ecs.h"
#include "core/api.h"

#include <string.h>

typedef struct component {
    const char *name;
    uint32_t size;
} component;

// By id less 1, their names copied; kept for the life of the process.
static component *registered;
static uint32_t registered_count, registered_capacity;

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

cog_component ecs_component_register(const char *name, uint32_t size) {
    static const char call[] = "ecs_api->component_register";
    if (!name || !*name) {
        core_api->fail_at_call(call, "name is %s", name ? "empty" : "NULL");
        return 0;
    }
    for (cog_component id = 1; id <= ecs_component_count(); id++) {
        if (strcmp(component_of(id)->name, name) == 0) {
            core_api->fail_at_call(call, "\"%s\" is registered already, as component %u", name, id);
            return 0;
        }
    }
    if (size > ECS_COMPONENT_MAX_SIZE) {
        core_api->fail_at_call(call, "\"%s\"'s size %u is more than a chunk holds, %u", name, size, ECS_COMPONENT_MAX_SIZE);
        return 0;
    }
    if (registered_count == registered_capacity) {
        registered_capacity = registered_capacity ? registered_capacity * 2 : 32;
        registered = core_api->realloc(registered, registered_capacity * sizeof *registered);
    }
    size_t length = strlen(name) + 1;
    registered[registered_count++] = (component){memcpy(core_api->alloc(length), name, length), size};
    return ecs_component_count();
}

bool ecs_component_info(cog_component id, const char **name, uint32_t *size) {
    const component *found = component_of(id);
    if (!found) {
        if (id) core_api->fail_at_call("ecs_api->component_info", "component %u is not registered", id);
        return false;
    }
    if (name) *name = found->name;
    if (size) *size = found->size;
    return true;
}
