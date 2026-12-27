// A message's fields, taken by name in any order by cog's JSON reader, a copy of which keeps where a value stands
// (architecture.md, MCP: The server).

#include "mcp/builtin/mcp.h"

bool cog_mcp_json_open(cog_bytes text, cog_json *value) {
    cog_json checked = *value = cog_json_open(text);
    cog_json_skip(&checked);
    if (cog_json_close(&checked)) return true;
    *value = checked;
    return false;
}

cog_json cog_mcp_json_find_field(cog_json object, const char *name) {
    cog_json_string field;
    cog_json_begin_object(&object); // of what is no object, a problem, which ends the loop
    while (cog_json_take_field(&object, &field)) {
        if (cog_json_is_equal(field, name)) return object;
        cog_json_skip(&object);
    }
    return (cog_json){};
}

cog_bytes cog_mcp_json_get_bytes(cog_json value) {
    if (cog_json_get_type(&value) == COG_JSON_NONE) return (cog_bytes){};
    const char *first = value.at; // past the spaces before it
    cog_json_skip(&value);
    return (cog_bytes){first, (size_t)(value.at - first)};
}

bool cog_mcp_json_copy_string(cog_json value, char *copy, size_t size) {
    cog_json_string string = cog_json_read_string(&value);
    cog_json_copy_string(&value, string, copy, size);
    return !value.problem[0];
}
