// ecs's register function and the api it registers (architecture.md, Plugins; api.md, ecs).

#include "ecs/builtin/ecs.h"
#include "cog.h"

static const cog_ecs_api api = {
    .world_create = ecs_world_create,
    .world_destroy = ecs_world_destroy,
    .world_shrink = ecs_world_shrink,
    .world_head = ecs_world_head,
    .world_take_version = ecs_world_take_version,
    .entity_is_alive = ecs_entity_is_alive,
    .component_register = ecs_component_register,
    .component_info = ecs_component_info,
    .query_create = ecs_query_create,
    .query_destroy = ecs_query_destroy,
    .query_chunks = ecs_query_chunks,
    .entity_read = ecs_entity_read,
    .entity_write = ecs_entity_write,
    .world_get_command_buffer = ecs_world_get_command_buffer,
    .command_buffer_discard = ecs_command_buffer_discard,
    .command_buffer_create_entities = ecs_command_buffer_create_entities,
    .command_buffer_destroy_entities = ecs_command_buffer_destroy_entities,
    .command_buffer_add = ecs_command_buffer_add,
    .command_buffer_remove = ecs_command_buffer_remove,
    .command_buffer_set = ecs_command_buffer_set,
    .command_buffer_set_or_add = ecs_command_buffer_set_or_add,
    .world_submit = ecs_world_submit,
    .world_drain_buffers = ecs_world_drain_buffers,
    .command_buffer_apply = ecs_command_buffer_apply,
    .command_buffer_add_components = ecs_command_buffer_add_components,
    .component_describe = ecs_component_describe,
    .component_get_desc = ecs_component_get_desc,
    .component_find = ecs_component_find,
    .prefab_get_command_buffer = ecs_prefab_get_command_buffer,
    .command_buffer_set_entity_name = ecs_command_buffer_set_entity_name,
    .prefab_create = ecs_prefab_create,
    .prefab_destroy = ecs_prefab_destroy,
    .prefab_get = ecs_prefab_get,
    .prefab_get_state = ecs_prefab_get_state,
    .prefab_find = ecs_prefab_find,
    .prefab_read = ecs_prefab_read,
    .command_buffer_instantiate_prefab = ecs_command_buffer_instantiate_prefab,
    .world_set_time = ecs_world_set_time,
    .world_get_time = ecs_world_get_time,
    .string_set = ecs_string_set,
    .prefabs_load = ecs_prefabs_load,
    .prefabs_unload = ecs_prefabs_unload,
    .derived_check_register = ecs_derived_check_register,
    .component_is_derived = ecs_component_is_derived,
    .get_worlds = ecs_get_worlds,
};

// cog's ecs, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_ECS_API_VERSION;
    return (void *)&api;
}

void cog_ecs_builtin_register(void) {
    cog_api_register(COG_ECS_API, construct_api, nullptr);
}
