// What the scene tests built from entities share: buffers applied at once, an entity made or destroyed, a component
// set or removed, a local transform written in place, an entity's mesh and material, and components of a size for
// material instance data.

#pragma once

#include "test.h"

#include "cog.h"

#include <stdio.h>

// Applies buffer to world at once.
static inline void drain(cog_world world, cog_command_buffer buffer) {
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
}

// An entity of world made with count components of values, through a buffer drained at once.
static inline cog_entity entity_in(cog_world world, const cog_component *components, const void *const *values,
                                   uint32_t count) {
    cog_entity entity;
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_create_entities(buffer, 1, components, values, count, &entity);
    drain(world, buffer);
    return entity;
}

// Sets entity's component to value, adding it where entity lacks it, or removes it for NULL, drained at once.
static inline void put(cog_world world, cog_entity entity, cog_component component, const void *value) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    if (value) ecs_api->command_buffer_set_or_add(buffer, &entity, 1, component, value);
    else ecs_api->command_buffer_remove(buffer, &entity, 1, component);
    drain(world, buffer);
}

// Destroys entity, drained at once.
static inline void destroy_entity(cog_world world, cog_entity entity) {
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    ecs_api->command_buffer_destroy_entities(buffer, &entity, 1);
    drain(world, buffer);
}

// entity's local transform in world, written in place.
static inline cog_transform *transform_of(cog_world world, cog_entity entity) {
    return ecs_api->entity_write(world, entity, scene_api->transform_component());
}

static inline bool same_entity(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// What entity of world carries: its mesh and its material, {0} for none.
static inline cog_mesh mesh_of(cog_world world, cog_entity entity) {
    const cog_mesh *mesh = ecs_api->entity_read(world, entity, scene_api->mesh_component());
    return mesh ? *mesh : (cog_mesh){};
}

static inline cog_material material_of(cog_world world, cog_entity entity) {
    const cog_material *material = ecs_api->entity_read(world, entity, scene_api->material_component());
    return material ? *material : (cog_material){};
}

// Whether a module, and not the game, gave entity its mesh, and its material.
static inline bool is_mesh_derived(cog_world world, cog_entity entity) {
    return ecs_api->component_is_derived(world, entity, scene_api->mesh_component());
}

static inline bool is_material_derived(cog_world world, cog_entity entity) {
    return ecs_api->component_is_derived(world, entity, scene_api->material_component());
}

// A material made into res of "cog:shaders/unlit".
static inline cog_material make_unlit_into(cog_resource res) {
    return scene_api->material_create(res, &(cog_material_desc){.shader = gfx_api->shader_get("cog:shaders/unlit")});
}

// entity's local position in world, written in place.
static inline void move_to(cog_world world, cog_entity entity, cog_vec3 position) {
    transform_of(world, entity)->position = position;
}

// A component of size bytes, registered the first time it is asked for, for a material to name as its instance
// component: a few sizes per test program.
static inline cog_component sized_component(uint32_t size) {
    static struct {
        uint32_t size;
        cog_component component;
    } made[8];
    static uint32_t count;
    for (uint32_t i = 0; i < count; i++)
        if (made[i].size == size) return made[i].component;
    char name[32];
    snprintf(name, sizeof name, "test:instance_%u", size);
    made[count].size = size;
    made[count].component = ecs_api->component_register(name, size);
    return made[count++].component;
}
