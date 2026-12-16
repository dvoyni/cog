// ecs's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog.h"

// Worlds
void cog_world_shrink(cog_world) {}

// Queries
cog_query cog_query_create(cog_world, const cog_term *, uint32_t) { return (cog_query){}; }
void cog_query_destroy(cog_query) {}
cog_chunk *cog_query_chunks(cog_query, uint32_t *) { return NULL; }

// One entity
const void *cog_entity_read(cog_world, cog_entity, cog_component) { return NULL; }
void *cog_entity_write(cog_world, cog_entity, cog_component) { return NULL; }

// Command buffers
void cog_command_buffer_destroy_entities(cog_command_buffer, const cog_entity *, uint32_t) {}
void cog_command_buffer_destroy_nodes(cog_command_buffer, const cog_entity *, uint32_t) {}
void cog_command_buffer_add(cog_command_buffer, const cog_entity *, uint32_t, cog_component, const void *) {}
void cog_command_buffer_remove(cog_command_buffer, const cog_entity *, uint32_t, cog_component) {}
void cog_command_buffer_set(cog_command_buffer, const cog_entity *, uint32_t, cog_component, const void *) {}

// The tree
cog_entity cog_world_first_root(cog_world) { return (cog_entity){}; }
cog_entity cog_world_last_root(cog_world) { return (cog_entity){}; }
