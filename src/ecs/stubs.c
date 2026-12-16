// ecs's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Worlds
void cog_world_shrink(cog_world) {}

// Command buffers
void cog_command_buffer_destroy_entities(cog_command_buffer, const cog_entity *, uint32_t) {}
void cog_command_buffer_destroy_nodes(cog_command_buffer, const cog_entity *, uint32_t) {}
void cog_command_buffer_add(cog_command_buffer, const cog_entity *, uint32_t, cog_component, const void *) {}
void cog_command_buffer_remove(cog_command_buffer, const cog_entity *, uint32_t, cog_component) {}
void cog_command_buffer_set(cog_command_buffer, const cog_entity *, uint32_t, cog_component, const void *) {}

// The tree
cog_entity cog_world_first_root(cog_world) { return (cog_entity){}; }
cog_entity cog_world_last_root(cog_world) { return (cog_entity){}; }
