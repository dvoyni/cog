// ecs's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Command buffers
void cog_command_buffer_destroy_nodes(cog_command_buffer, const cog_entity *, uint32_t) {}

// The tree
cog_entity cog_world_first_root(cog_world) { return (cog_entity){}; }
cog_entity cog_world_last_root(cog_world) { return (cog_entity){}; }
