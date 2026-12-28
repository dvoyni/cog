// The calls agents make of the tools, run between updates, and the api a tool reads its arguments and writes its answer
// through (architecture.md, MCP: Offering a tool, and When a tool runs).

#include "json/json.h"
#include "mcp/builtin/mcp.h"

#include <stdio.h>
#include <string.h>

double cog_mcp_call_limit = 30;

static cog_mcp_open_call *first_call; // in the order they came
static uint32_t last_id;
static uint64_t current_update; // how many updates have run, as between_updates was given it

cog_mcp_open_call *cog_mcp_call_open(const cog_mcp_tool_desc *tool, const cog_mcp_arguments *arguments,
                                     cog_bytes request_id, bool is_newer) {
    cog_mcp_open_call *call = core_api->alloc(sizeof *call), **end = &first_call;
    *call = (cog_mcp_open_call){
        .id = ++last_id,
        .tool = tool,
        .arguments = *arguments,
        .request_id = memcpy(core_api->alloc(request_id.size), request_id.ptr, request_id.size),
        .request_id_size = request_id.size,
        .is_newer = is_newer,
        .state = tool->state_size ? memset(core_api->alloc(tool->state_size), 0, tool->state_size) : nullptr,
        .opened_at = core_api->get_time(),
    };
    cog_json_writer_begin_object(&call->answer, nullptr);
    while (*end) end = &(*end)->next;
    *end = call;
    return call;
}

static void cancel(cog_mcp_open_call *call) {
    if (call->tool->cancel) call->tool->cancel(call->tool->payload, call->state);
    call->has_ended = true;
}

void cog_mcp_call_close(cog_mcp_open_call *call) {
    if (!call->has_ended) cancel(call);
    cog_mcp_open_call **link = &first_call;
    while (*link != call) link = &(*link)->next;
    *link = call->next;
    cog_mcp_arguments_free(&call->arguments);
    core_api->free(call->request_id);
    core_api->free(call->state);
    core_api->free(call->failure);
    core_api->free(call->answer.ptr);
    cog_mcp_picture_free(&call->picture);
    core_api->free(call);
}

// ---- what a tool calls

// The call a tool was given, while it runs; otherwise says that it has ended.
static cog_mcp_open_call *find_call(const char *function, cog_mcp_call call) {
    for (cog_mcp_open_call *open = first_call; open; open = open->next)
        if (open->id == call.id && !open->has_ended && call.arguments < open->arguments.object_count) return open;
    core_api->fail_at_call(function, "the call has ended, or is none");
    return nullptr;
}

constexpr cog_mcp_type any_type = COG_MCP_STRINGS + 1, any_list = any_type + 1;

// Whether a parameter of that type is one a call for wanted reads.
static bool is_type_wanted(cog_mcp_type type, cog_mcp_type wanted) {
    if (wanted == any_list) return type == COG_MCP_LIST || type == COG_MCP_STRINGS;
    return wanted == any_type || type == wanted;
}

// The argument of that name and type, or NULL where the agent gave none, or, saying so, where the tool has no such
// parameter.
static const cog_mcp_argument *find_argument(const char *function, cog_mcp_call call, const char *name,
                                             cog_mcp_type type) {
    static const char *const types[] = {
        [COG_MCP_NUMBER] = "number",
        [COG_MCP_STRING] = "string",
        [COG_MCP_BOOL] = "bool",
        [COG_MCP_CHOICE] = "choice",
        [COG_MCP_LIST] = "list of objects",
        [COG_MCP_OBJECT] = "object",
        [COG_MCP_STRINGS] = "list of strings",
        [any_type] = "parameter",
        [any_list] = "list",
    };
    const cog_mcp_open_call *open = find_call(function, call);
    if (!open) return nullptr;
    const cog_mcp_argument_object *object = &open->arguments.objects[call.arguments];
    for (uint32_t i = 0; name && i < object->parameter_count; i++) {
        if (strcmp(object->parameters[i].name, name) != 0) continue;
        if (!is_type_wanted(object->parameters[i].type, type)) break;
        const cog_mcp_argument *argument = &open->arguments.arguments[object->first_argument + i];
        return argument->is_given ? argument : nullptr;
    }
    core_api->fail_at_call(function, "%s has no %s named %s", open->tool->name, types[type], name ? name : "NULL");
    return nullptr;
}

static bool call_has_argument(cog_mcp_call call, const char *name) {
    return find_argument("mcp_api->call_has_argument", call, name, any_type);
}

static double call_get_number(cog_mcp_call call, const char *name, double default_value) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_number", call, name, COG_MCP_NUMBER);
    return argument ? argument->number : default_value;
}

static const char *call_get_string(cog_mcp_call call, const char *name, const char *default_value) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_string", call, name, COG_MCP_STRING);
    return argument ? argument->text : default_value;
}

static bool call_get_bool(cog_mcp_call call, const char *name, bool default_value) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_bool", call, name, COG_MCP_BOOL);
    return argument ? argument->flag : default_value;
}

static uint32_t call_get_choice(cog_mcp_call call, const char *name, uint32_t default_index) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_choice", call, name, COG_MCP_CHOICE);
    return argument ? argument->choice : default_index;
}

static uint32_t call_get_count(cog_mcp_call call, const char *name) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_count", call, name, any_list);
    return argument ? argument->list.count : 0;
}

static cog_mcp_call call_get_item(cog_mcp_call call, const char *name, uint32_t index) {
    const char *function = "mcp_api->call_get_item";
    const cog_mcp_argument *argument = find_argument(function, call, name, COG_MCP_LIST);
    if (argument && index < argument->list.count)
        return (cog_mcp_call){call.id, argument->list.first + index};
    if (argument)
        core_api->fail_at_call(function, "%s has %u items, and none at %u", name, argument->list.count, index);
    return (cog_mcp_call){};
}

static cog_bytes call_get_object(cog_mcp_call call, const char *name) {
    const cog_mcp_argument *argument = find_argument("mcp_api->call_get_object", call, name, COG_MCP_OBJECT);
    return argument ? argument->object : (cog_bytes){};
}

static const char *call_get_item_string(cog_mcp_call call, const char *name, uint32_t index) {
    const char *function = "mcp_api->call_get_item_string";
    const cog_mcp_argument *argument = find_argument(function, call, name, COG_MCP_STRINGS);
    if (argument && index < argument->list.count)
        return find_call(function, call)->arguments.arguments[argument->list.first + index].text;
    if (argument)
        core_api->fail_at_call(function, "%s has %u strings, and none at %u", name, argument->list.count, index);
    return nullptr;
}

// Whether the innermost that is open in the answer, which is itself an object, is a list.
static bool is_in_list(const cog_mcp_open_call *open) {
    return !(open->answer.objects & 1);
}

// The call whose answer a value of that name may be written into now: inside a list it has none, and elsewhere it has
// one; otherwise says why not.
static cog_mcp_open_call *find_call_to_write(const char *function, cog_mcp_call call, const char *name) {
    cog_mcp_open_call *open = find_call(function, call);
    if (!open || is_in_list(open) == !name) return open;
    if (name) core_api->fail_at_call(function, "\"%s\" is written into a list, whose items have no names", name);
    else core_api->fail_at_call(function, "name is NULL outside a list");
    return nullptr;
}

static void call_write_number(cog_mcp_call call, const char *name, double value) {
    cog_mcp_open_call *open = find_call_to_write("mcp_api->call_write_number", call, name);
    if (open) cog_json_write_double(&open->answer, name, value);
}

static void call_write_string(cog_mcp_call call, const char *name, const char *value) {
    cog_mcp_open_call *open = find_call_to_write("mcp_api->call_write_string", call, name);
    if (open) cog_json_write_string(&open->answer, name, value);
}

static void call_write_bool(cog_mcp_call call, const char *name, bool value) {
    cog_mcp_open_call *open = find_call_to_write("mcp_api->call_write_bool", call, name);
    if (open) cog_json_write_bool(&open->answer, name, value);
}

// Begins an object or a list inside the answer.
static void begin_nested(const char *function, cog_mcp_call call, const char *name, bool is_list) {
    cog_mcp_open_call *open = find_call_to_write(function, call, name);
    if (!open) return;
    if (open->answer.depth == COG_JSON_MAX_DEPTH) {
        core_api->fail_at_call(function, "%d objects and lists are open already", COG_JSON_MAX_DEPTH);
        return;
    }
    if (is_list) cog_json_writer_begin_array(&open->answer, name);
    else cog_json_writer_begin_object(&open->answer, name);
}

// Ends the innermost object or list, but the answer itself.
static void end_innermost(cog_mcp_open_call *open) {
    if (is_in_list(open)) cog_json_writer_end_array(&open->answer);
    else cog_json_writer_end_object(&open->answer);
}

// Ends the innermost, where it is what the tool says it ends.
static void end_nested(const char *function, cog_mcp_call call, bool is_list) {
    cog_mcp_open_call *open = find_call(function, call);
    if (!open) return;
    if (open->answer.depth > 1 && is_in_list(open) == is_list) end_innermost(open);
    else core_api->fail_at_call(function, "the innermost that the tool began is no %s", is_list ? "list" : "object");
}

static void call_begin_object(cog_mcp_call call, const char *name) {
    begin_nested("mcp_api->call_begin_object", call, name, false);
}

static void call_end_object(cog_mcp_call call) {
    end_nested("mcp_api->call_end_object", call, false);
}

static void call_begin_list(cog_mcp_call call, const char *name) {
    begin_nested("mcp_api->call_begin_list", call, name, true);
}

static void call_end_list(cog_mcp_call call) {
    end_nested("mcp_api->call_end_list", call, true);
}

static void call_write_json(cog_mcp_call call, const char *name, const char *json) {
    const char *function = "mcp_api->call_write_json";
    if (!json) {
        core_api->fail_at_call(function, "json is NULL");
        return;
    }
    cog_json value;
    if (!cog_mcp_json_open((cog_bytes){json, strlen(json)}, &value)) {
        core_api->fail_at_call(function, "the text is not JSON: %s", value.problem);
        return;
    }
    cog_mcp_open_call *open = find_call(function, call);
    if (!open) return;
    cog_bytes bytes = cog_mcp_json_get_bytes(value);
    if (name || is_in_list(open) || cog_json_get_type(&value) != COG_JSON_OBJECT) {
        if (find_call_to_write(function, call, name)) cog_json_write_json(&open->answer, name, bytes);
        return;
    }
    // With no name, an object's fields join those of the object being written.
    cog_json_string field;
    cog_json_begin_object(&value);
    if (cog_json_take_field(&value, &field))
        cog_json_write_fields(&open->answer, (cog_bytes){(const char *)bytes.ptr + 1, bytes.size - 2});
}

static void call_write_picture(cog_mcp_call call, cog_bytes png) {
    static const uint8_t signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const char *function = "mcp_api->call_write_picture";
    cog_mcp_open_call *open = find_call(function, call);
    if (!open) return;
    if (!png.ptr || png.size < sizeof signature || memcmp(png.ptr, signature, sizeof signature) != 0)
        core_api->fail_at_call(function, "the bytes are no PNG");
    else if (open->picture.png) core_api->fail_at_call(function, "the answer has a picture already");
    else cog_mcp_picture_start(&open->picture, png);
}

static bool call_fail(cog_mcp_call call, const char *text) {
    cog_mcp_open_call *open = find_call("mcp_api->call_fail", call);
    if (!open) return true;
    core_api->free(open->failure);
    open->failure = cog_mcp_copy_text(text ? text : "");
    return true;
}

static uint64_t call_get_update(cog_mcp_call call) {
    return find_call("mcp_api->call_get_update", call) ? current_update : 0;
}

static void call_keep_update(cog_mcp_call call) {
    cog_mcp_open_call *open = find_call("mcp_api->call_keep_update", call);
    if (!open) return;
    open->is_update_kept = true;
    open->kept_update = current_update;
}

// ---- running them

// Ends a call open too long, whose agent is still there to read why.
static void give_up(cog_mcp_open_call *open) {
    char why[256];
    snprintf(why, sizeof why, "%s was given up: it has not answered in %g seconds", open->tool->name,
             cog_mcp_call_limit);
    call_fail((cog_mcp_call){.id = open->id}, why);
    cancel(open);
}

bool cog_mcp_call_has_answer(const cog_mcp_open_call *call) {
    return call->has_ended && (call->failure || cog_mcp_picture_is_ready(&call->picture));
}

void cog_mcp_calls_run(uint64_t updates) {
    current_update = updates;
    for (cog_mcp_open_call *open = first_call; open; open = open->next) {
        if (open->has_ended) continue;
        cog_mcp_call call = {.id = open->id};
        if (!open->tool->call(open->tool->payload, open->state, call)) {
            if (core_api->get_time() - open->opened_at >= cog_mcp_call_limit) give_up(open);
            continue;
        }
        while (open->answer.depth > 1) end_innermost(open);
        // Last, so that it counts should the tool have written one of its own.
        uint64_t update = open->is_update_kept ? open->kept_update : updates;
        cog_json_write_int64(&open->answer, "update", (int64_t)update);
        cog_json_writer_end_object(&open->answer);
        open->has_ended = true;
    }
}

// ---- the api

static const cog_mcp_api api = {
    .tool_register = cog_mcp_tool_register,
    .call_has_argument = call_has_argument,
    .call_get_number = call_get_number,
    .call_get_string = call_get_string,
    .call_get_bool = call_get_bool,
    .call_get_choice = call_get_choice,
    .call_get_count = call_get_count,
    .call_get_item = call_get_item,
    .call_write_number = call_write_number,
    .call_write_string = call_write_string,
    .call_write_bool = call_write_bool,
    .call_begin_object = call_begin_object,
    .call_end_object = call_end_object,
    .call_begin_list = call_begin_list,
    .call_end_list = call_end_list,
    .call_write_json = call_write_json,
    .call_write_picture = call_write_picture,
    .call_fail = call_fail,
    .call_get_update = call_get_update,
    .call_keep_update = call_keep_update,
    .call_get_object = call_get_object,
    .call_get_item_string = call_get_item_string,
};

// cog's MCP, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_MCP_API_VERSION;
    return (void *)&api;
}

void cog_mcp_register_api(void) {
    cog_api_register(COG_MCP_API, construct_api, nullptr);
}
