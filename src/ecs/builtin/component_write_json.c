// cog_component_write_json, one component's value written as JSON for one who looks, as an agent's tool
// (architecture.md, ECS, A prefab's file), in an object file of its own, for its callers alone. Its fields are written
// by entity_write_json.c.

#include "ecs/builtin/ecs.h"
#include "core/api.h"
#include "cog/json.h"

bool cog_component_write_json(cog_component component, cog_json_writer *out, const char *name, const void *value,
                              const cog_component_writing *writing) {
    static const char call[] = "cog_component_write_json";
    if (!writing || !writing->write_entity) {
        core_api->fail_at_call(call, writing ? "writing lacks write_entity" : "writing is NULL");
        return false;
    }
    cog_component_desc desc;
    if (!ecs_component_get_desc(component, &desc)) return false;
    const cog_field *fields = writing->is_inspected ? desc.inspected : desc.fields;
    uint32_t field_count = writing->is_inspected ? desc.inspected_count : desc.field_count;
    bool is_tag = !ecs_component_size(component);
    if (!field_count && (writing->is_inspected || !is_tag)) return false;
    if (!value && !is_tag) {
        core_api->fail_at_call(call, "value is NULL");
        return false;
    }
    ecs_entity_writing with = {.out = out, .time = (float)writing->time, .shown = writing};
    return ecs_component_write_fields(&with, name, fields, field_count, value);
}
