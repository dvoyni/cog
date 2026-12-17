// What the scene tests built from entities share: buffers applied at once, a component set or removed, a local
// transform written in place, and an entity's mesh and material.

#pragma once

#include "cog.h"

// Applies buffer to world at once.
static inline void drain(cog_world world, cog_command_buffer buffer) {
    cog_world_submit(world, buffer);
    cog_world_drain_buffers(world);
}

// Sets entity's component to value, adding it where entity lacks it, or removes it for NULL, drained at once.
static inline void put(cog_world world, cog_entity entity, cog_component component, const void *value) {
    cog_command_buffer buffer = cog_world_get_command_buffer(world);
    if (value) cog_command_buffer_set_or_add(buffer, &entity, 1, component, value);
    else cog_command_buffer_remove(buffer, &entity, 1, component);
    drain(world, buffer);
}

// entity's local transform in world, written in place.
static inline cog_transform *transform_of(cog_world world, cog_entity entity) {
    return cog_entity_write(world, entity, COG_TRANSFORM);
}

static inline bool same_entity(cog_entity a, cog_entity b) {
    return a.index == b.index && a.generation == b.generation;
}

// What entity of world carries: its mesh and its material, {0} for none.
static inline cog_mesh mesh_of(cog_world world, cog_entity entity) {
    const cog_mesh *mesh = cog_entity_read(world, entity, COG_MESH);
    return mesh ? *mesh : (cog_mesh){};
}

static inline cog_material material_of(cog_world world, cog_entity entity) {
    const cog_material *material = cog_entity_read(world, entity, COG_MATERIAL);
    return material ? *material : (cog_material){};
}
