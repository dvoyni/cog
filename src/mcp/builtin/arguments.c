// A call's arguments, read once from the agent's JSON by the tool's table of parameters, before the tool runs: what the
// tool then reads is there and right, or was not given (architecture.md, MCP: Offering a tool).

#include "mcp/builtin/mcp.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef struct argument_reader {
    cog_mcp_arguments *arguments;
    char *next_text; // where the next string goes, in the arguments' texts
    char *problem;
    size_t problem_size;
} argument_reader;

// Adds to what the agent is told is wrong.
[[gnu::format(printf, 2, 3)]] static void add_problem(argument_reader *in, const char *format, ...) {
    size_t used = strlen(in->problem);
    va_list values;
    va_start(values, format);
    vsnprintf(in->problem + used, in->problem_size - used, format, values);
    va_end(values);
}

static const char *get_type_text(cog_json_type type) {
    switch (type) {
    case COG_JSON_NULL: return "null";
    case COG_JSON_BOOL: return "a boolean";
    case COG_JSON_NUMBER: return "a number";
    case COG_JSON_STRING: return "a string";
    case COG_JSON_ARRAY: return "a list";
    default: return "an object";
    }
}

static void *grow(void *items, size_t *capacity, size_t count, size_t item_size) {
    if (count <= *capacity) return items;
    *capacity = *capacity * 2 + count;
    return core_api->realloc(items, *capacity * item_size);
}

// Adds arguments, none given yet.
static void add_arguments(cog_mcp_arguments *arguments, uint32_t count) {
    arguments->arguments = grow(arguments->arguments, &arguments->argument_capacity, arguments->argument_count + count,
                                sizeof *arguments->arguments);
    for (uint32_t i = 0; i < count; i++) arguments->arguments[arguments->argument_count++] = (cog_mcp_argument){};
}

// Adds an object with none of its arguments given yet.
static void add_object(cog_mcp_arguments *arguments, const cog_mcp_parameter *parameters, uint32_t count) {
    arguments->objects = grow(arguments->objects, &arguments->object_capacity, arguments->object_count + 1,
                              sizeof *arguments->objects);
    arguments->objects[arguments->object_count++] =
        (cog_mcp_argument_object){parameters, count, (uint32_t)arguments->argument_count};
    add_arguments(arguments, count);
}

static bool read_object(argument_reader *in, uint32_t index, cog_json object, const char *path);

// Reads a list of objects, whose place path gives.
static bool read_list(argument_reader *in, const cog_mcp_parameter *parameter, cog_json value, const char *path,
                      cog_mcp_argument *argument) {
    uint32_t first = (uint32_t)in->arguments->object_count, count = 0;
    cog_json items = value;
    cog_json_begin_array(&items);
    for (; cog_json_take_item(&items); count++) {
        cog_json_type type = cog_json_get_type(&items);
        if (type != COG_JSON_OBJECT) {
            add_problem(in, "%s[%u] must be an object, not %s", path, count, get_type_text(type));
            return false;
        }
        add_object(in->arguments, parameter->parameters, parameter->parameter_count);
        cog_json_skip(&items);
    }
    cog_json_begin_array(&value);
    for (uint32_t i = 0; cog_json_take_item(&value); i++) {
        char item_path[256];
        snprintf(item_path, sizeof item_path, "%s[%u]", path, i);
        if (!read_object(in, first + i, value, item_path)) return false;
        cog_json_skip(&value);
    }
    argument->list.first = first;
    argument->list.count = count;
    return true;
}

static bool read_string(argument_reader *in, cog_json value, const char *path, const char **text) {
    if (!cog_mcp_json_copy_string(value, in->next_text, cog_mcp_json_get_bytes(value).size)) {
        add_problem(in, "%s holds the character U+0000 or half a surrogate pair, which no text here may", path);
        return false;
    }
    *text = in->next_text;
    in->next_text += strlen(in->next_text) + 1;
    return true;
}

// Reads a list of strings, whose place path gives.
static bool read_strings(argument_reader *in, cog_json value, const char *path, cog_mcp_argument *argument) {
    argument->list.first = (uint32_t)in->arguments->argument_count;
    cog_json_begin_array(&value);
    for (; cog_json_take_item(&value); argument->list.count++) {
        char item_path[256];
        snprintf(item_path, sizeof item_path, "%s[%u]", path, argument->list.count);
        cog_json_type type = cog_json_get_type(&value);
        if (type != COG_JSON_STRING) {
            add_problem(in, "%s must be a string, not %s", item_path, get_type_text(type));
            return false;
        }
        add_arguments(in->arguments, 1);
        cog_mcp_argument *item = &in->arguments->arguments[argument->list.first + argument->list.count];
        if (!read_string(in, value, item_path, &item->text)) return false;
        cog_json_skip(&value);
    }
    return true;
}

// Copies an object as it is, what is in it being the tool's to check.
static void copy_object(argument_reader *in, cog_json value, cog_bytes *object) {
    cog_bytes bytes = cog_mcp_json_get_bytes(value);
    *object = (cog_bytes){memcpy(in->next_text, bytes.ptr, bytes.size), bytes.size};
    in->next_text += bytes.size;
}

static bool read_choice(argument_reader *in, const cog_mcp_parameter *parameter, cog_json value, const char *path,
                        uint32_t *choice) {
    const char *text;
    if (!read_string(in, value, path, &text)) return false;
    for (*choice = 0; *choice < parameter->choice_count; ++*choice)
        if (strcmp(parameter->choices[*choice], text) == 0) return true;
    add_problem(in, "%s is \"%.64s\", which is none of ", path, text);
    for (uint32_t i = 0; i < parameter->choice_count; i++)
        add_problem(in, "%s\"%s\"", i ? ", " : "", parameter->choices[i]);
    return false;
}

// Reads one argument, whose place path gives.
static bool read_argument(argument_reader *in, const cog_mcp_parameter *parameter, cog_json value, const char *path,
                          cog_mcp_argument *argument) {
    static const cog_json_type types[] = {
        [COG_MCP_NUMBER] = COG_JSON_NUMBER,
        [COG_MCP_STRING] = COG_JSON_STRING,
        [COG_MCP_BOOL] = COG_JSON_BOOL,
        [COG_MCP_CHOICE] = COG_JSON_STRING,
        [COG_MCP_LIST] = COG_JSON_ARRAY,
        [COG_MCP_OBJECT] = COG_JSON_OBJECT,
        [COG_MCP_STRINGS] = COG_JSON_ARRAY,
    };
    cog_json_type type = cog_json_get_type(&value);
    if (type != types[parameter->type]) {
        add_problem(in, "%s must be %s, not %s", path, get_type_text(types[parameter->type]), get_type_text(type));
        return false;
    }
    argument->is_given = true;
    switch (parameter->type) {
    case COG_MCP_NUMBER:
        argument->number = cog_json_read_double(&value);
        if (!value.problem[0]) return true;
        add_problem(in, "%s is too large a number", path);
        return false;
    case COG_MCP_STRING: return read_string(in, value, path, &argument->text);
    case COG_MCP_BOOL: argument->flag = cog_json_read_bool(&value); return true;
    case COG_MCP_CHOICE: return read_choice(in, parameter, value, path, &argument->choice);
    case COG_MCP_LIST: return read_list(in, parameter, value, path, argument);
    case COG_MCP_OBJECT: copy_object(in, value, &argument->object); return true;
    case COG_MCP_STRINGS: return read_strings(in, value, path, argument);
    }
    return false;
}

// Reads the object at index by its parameters. path is its place: "" for the arguments themselves, or "units[2]".
static bool read_object(argument_reader *in, uint32_t index, cog_json object, const char *path) {
    const cog_mcp_argument_object read = in->arguments->objects[index];
    cog_json_string name;
    cog_json_begin_object(&object); // of none, a problem, which ends the loop
    for (; cog_json_take_field(&object, &name); cog_json_skip(&object)) {
        char argument_path[320];
        uint32_t i = 0;
        while (i < read.parameter_count && !cog_json_is_equal(name, read.parameters[i].name)) i++;
        if (i == read.parameter_count) {
            add_problem(in, "there is no argument \"%.*s\"%s%s; there %s", (int)(name.size < 64 ? name.size : 64),
                        name.ptr, *path ? " in " : "", path, read.parameter_count ? "are: " : "are none");
            for (i = 0; i < read.parameter_count; i++)
                add_problem(in, "%s\"%s\"", i ? ", " : "", read.parameters[i].name);
            return false;
        }
        if (cog_json_get_type(&object) == COG_JSON_NULL) continue; // as agents leave one out
        snprintf(argument_path, sizeof argument_path, "%s%s%s", path, *path ? "." : "", read.parameters[i].name);
        cog_mcp_argument argument = {}; // the arguments may move as a list's are added
        if (!read_argument(in, &read.parameters[i], object, argument_path, &argument)) return false;
        in->arguments->arguments[read.first_argument + i] = argument;
    }
    for (uint32_t i = 0; i < read.parameter_count; i++) {
        if (!read.parameters[i].is_required || in->arguments->arguments[read.first_argument + i].is_given) continue;
        add_problem(in, "%s%s%s is missing", path, *path ? "." : "", read.parameters[i].name);
        return false;
    }
    return true;
}

bool cog_mcp_arguments_read(cog_mcp_arguments *arguments, const cog_mcp_tool_desc *tool, cog_json object,
                            char *problem, size_t problem_size) {
    *arguments = (cog_mcp_arguments){.texts = core_api->alloc(cog_mcp_json_get_bytes(object).size)};
    *problem = 0;
    add_object(arguments, tool->parameters, tool->parameter_count);
    argument_reader in = {arguments, arguments->texts, problem, problem_size};
    return read_object(&in, 0, object, "");
}

void cog_mcp_arguments_free(cog_mcp_arguments *arguments) {
    core_api->free(arguments->objects);
    core_api->free(arguments->arguments);
    core_api->free(arguments->texts);
    *arguments = (cog_mcp_arguments){};
}
