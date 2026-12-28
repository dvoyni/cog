// The tools the game and its plugins offer, and the schema an agent reads of each (architecture.md, MCP: Offering a
// tool).

#include "mcp/builtin/mcp.h"

#include <string.h>

static const char register_call[] = "mcp_api->tool_register";

static cog_mcp_tool_desc *tools; // each with a name and a description of its own, from core_api->alloc
static size_t tool_count, tool_capacity;
static bool is_loop_running;

void cog_mcp_end_registering(void) {
    is_loop_running = true;
}

const cog_mcp_tool_desc *cog_mcp_find_tool(const char *name) {
    for (size_t i = 0; i < tool_count; i++)
        if (strcmp(tools[i].name, name) == 0) return &tools[i];
    return nullptr;
}

// ---- registering

// Whether name is one the protocol lets a tool have.
static bool is_tool_name(const char *name) {
    static const char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.";
    size_t size = strlen(name);
    return size > 0 && size <= cog_mcp_most_tool_name && strspn(name, allowed) == size;
}

// Whether a table, inside depth lists, can be read by; otherwise says what is wrong with it.
static bool check_parameters(const char *tool, const cog_mcp_parameter *parameters, uint32_t count, int depth) {
    if (depth > cog_mcp_most_list_depth) {
        core_api->fail_at_call(register_call, "%s: more than %d lists are inside one another", tool,
                               cog_mcp_most_list_depth);
        return false;
    }
    if (count && !parameters) {
        core_api->fail_at_call(register_call, "%s: parameters is NULL with a count of %u", tool, count);
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        const cog_mcp_parameter *parameter = &parameters[i];
        const char *name = parameter->name;
        if (!name || !*name || strlen(name) > cog_mcp_most_parameter_name) {
            core_api->fail_at_call(register_call, "%s: parameter %u's name is not 1 to %zu bytes", tool, i,
                                   cog_mcp_most_parameter_name);
            return false;
        }
        for (uint32_t j = 0; j < i; j++) {
            if (strcmp(parameters[j].name, name) != 0) continue;
            core_api->fail_at_call(register_call, "%s: two parameters are named %s", tool, name);
            return false;
        }
        if ((uint32_t)parameter->type > COG_MCP_STRINGS) {
            core_api->fail_at_call(register_call, "%s: %s's type is %d, none of cog_mcp_type's", tool, name,
                                   (int)parameter->type);
            return false;
        }
        bool has_choices = parameter->choices && parameter->choice_count;
        for (uint32_t j = 0; has_choices && j < parameter->choice_count; j++) has_choices = parameter->choices[j];
        if (parameter->type == COG_MCP_CHOICE && !has_choices) {
            core_api->fail_at_call(register_call, "%s: %s has no choices, or a NULL one", tool, name);
            return false;
        }
        if (parameter->type == COG_MCP_LIST &&
            !check_parameters(tool, parameter->parameters, parameter->parameter_count, depth + 1))
            return false;
    }
    return true;
}

char *cog_mcp_copy_text(const char *text) {
    size_t size = strlen(text) + 1;
    return memcpy(core_api->alloc(size), text, size);
}

void cog_mcp_tool_register(const cog_mcp_tool_desc *desc) {
    if (!desc) {
        core_api->fail_at_call(register_call, "desc is NULL");
        return;
    }
    if (!desc->name || !is_tool_name(desc->name)) {
        core_api->fail_at_call(register_call, "the name \"%s\" is not 1 to %zu of A-Z, a-z, 0-9, _, - and .",
                               desc->name ? desc->name : "", cog_mcp_most_tool_name);
        return;
    }
    if (is_loop_running) {
        core_api->fail_at_call(register_call, "%s: the loop runs, and an agent has read the tools: register it before "
                                              "cog_run", desc->name);
        return;
    }
    if (!desc->description || !desc->call) {
        core_api->fail_at_call(register_call, "%s: %s is NULL", desc->name, desc->call ? "description" : "call");
        return;
    }
    if (!check_parameters(desc->name, desc->parameters, desc->parameter_count, 0)) return;
    cog_mcp_tool_desc *tool = (cog_mcp_tool_desc *)cog_mcp_find_tool(desc->name), replaced = {};
    if (tool) {
        replaced = *tool;
    } else {
        if (tool_count == tool_capacity) {
            tool_capacity = tool_capacity * 2 + 8;
            tools = core_api->realloc(tools, tool_capacity * sizeof *tools);
        }
        tool = &tools[tool_count++];
    }
    *tool = *desc;
    tool->name = cog_mcp_copy_text(desc->name);
    tool->description = cog_mcp_copy_text(desc->description);
    core_api->free((char *)replaced.name);
    core_api->free((char *)replaced.description);
}

// ---- the list

static void write_parameter(cog_json_writer *answer, const cog_mcp_parameter *parameter);

// Writes the JSON Schema of an object with these fields and no other.
static void write_object_schema(cog_json_writer *answer, const char *name, const cog_mcp_parameter *parameters,
                                uint32_t count) {
    cog_json_writer_begin_object(answer, name);
    cog_json_write_string(answer, "type", "object");
    cog_json_writer_begin_object(answer, "properties");
    bool has_required = false;
    for (uint32_t i = 0; i < count; i++) {
        write_parameter(answer, &parameters[i]);
        has_required |= parameters[i].is_required;
    }
    cog_json_writer_end_object(answer);
    if (has_required) {
        cog_json_writer_begin_array(answer, "required");
        for (uint32_t i = 0; i < count; i++)
            if (parameters[i].is_required) cog_json_write_string(answer, nullptr, parameters[i].name);
        cog_json_writer_end_array(answer);
    }
    cog_json_write_bool(answer, "additionalProperties", false);
    cog_json_writer_end_object(answer);
}

static void write_parameter(cog_json_writer *answer, const cog_mcp_parameter *parameter) {
    static const char *const types[] = {
        [COG_MCP_NUMBER] = "number",
        [COG_MCP_STRING] = "string",
        [COG_MCP_BOOL] = "boolean",
        [COG_MCP_CHOICE] = "string",
        [COG_MCP_LIST] = "array",
        [COG_MCP_OBJECT] = "object",
        [COG_MCP_STRINGS] = "array",
    };
    cog_json_writer_begin_object(answer, parameter->name);
    cog_json_write_string(answer, "type", types[parameter->type]);
    if (parameter->description) cog_json_write_string(answer, "description", parameter->description);
    if (parameter->type == COG_MCP_CHOICE) {
        cog_json_writer_begin_array(answer, "enum");
        for (uint32_t i = 0; i < parameter->choice_count; i++)
            cog_json_write_string(answer, nullptr, parameter->choices[i]);
        cog_json_writer_end_array(answer);
    }
    if (parameter->type == COG_MCP_LIST)
        write_object_schema(answer, "items", parameter->parameters, parameter->parameter_count);
    if (parameter->type == COG_MCP_OBJECT) cog_json_write_bool(answer, "additionalProperties", true);
    if (parameter->type == COG_MCP_STRINGS) {
        cog_json_writer_begin_object(answer, "items");
        cog_json_write_string(answer, "type", "string");
        cog_json_writer_end_object(answer);
    }
    cog_json_writer_end_object(answer);
}

void cog_mcp_write_tools(cog_json_writer *answer) {
    for (size_t i = 0; i < tool_count; i++) {
        const cog_mcp_tool_desc *tool = &tools[i];
        cog_json_writer_begin_object(answer, nullptr);
        cog_json_write_string(answer, "name", tool->name);
        cog_json_write_string(answer, "description", tool->description);
        write_object_schema(answer, "inputSchema", tool->parameters, tool->parameter_count);
        cog_json_writer_begin_object(answer, "annotations");
        cog_json_write_bool(answer, "readOnlyHint", tool->is_read_only);
        cog_json_writer_end_object(answer);
        cog_json_writer_end_object(answer);
    }
}
