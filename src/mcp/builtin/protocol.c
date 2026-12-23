// The Model Context Protocol, both its eras on one port, told apart by each request, since there is no session: the
// newer one, whose requests each carry their version and what the agent can do, and the older ones, which begin with
// initialize (architecture.md, MCP: The server).

#include "mcp/builtin/mcp.h"

#include <stdio.h>
#include <string.h>

static const char newer_version[] = "2026-07-28";

// The newest first. The oldest is also a request's that names none.
static const char *const older_versions[] = {"2025-11-25", "2025-06-18", "2025-03-26"};
constexpr size_t older_version_count = sizeof older_versions / sizeof *older_versions;

// The errors' codes, JSON-RPC's and the protocol's own.
constexpr int parse_error = -32700;
constexpr int invalid_request = -32600;
constexpr int unknown_method = -32601;
constexpr int invalid_parameters = -32602;
constexpr int header_mismatch = -32020;
constexpr int unsupported_version = -32022;

static bool is_older_version(const char *version) {
    for (size_t i = 0; i < older_version_count; i++)
        if (strcmp(version, older_versions[i]) == 0) return true;
    return false;
}

static bool is_same(cog_mcp_text text, const char *expected) {
    return text.size == strlen(expected) && (!text.size || memcmp(text.ptr, expected, text.size) == 0);
}

// ---- answers

static void begin_answer(cog_mcp_json_writer *answer, cog_mcp_text id) {
    cog_mcp_json_begin_object(answer, nullptr);
    cog_mcp_json_write_string(answer, "jsonrpc", "2.0");
    if (id.ptr) cog_mcp_json_write_value(answer, "id", id);
}

// Begins an error, which end_error ends.
static void begin_error(cog_mcp_json_writer *answer, cog_mcp_text id, int code, const char *message) {
    begin_answer(answer, id);
    cog_mcp_json_begin_object(answer, "error");
    cog_mcp_json_write_integer(answer, "code", code);
    cog_mcp_json_write_string(answer, "message", message);
}

static void end_error(cog_mcp_json_writer *answer) {
    cog_mcp_json_end_object(answer);
    cog_mcp_json_end_object(answer);
}

static int refuse(cog_mcp_json_writer *answer, cog_mcp_text id, int status, int code, const char *message) {
    begin_error(answer, id, code, message);
    end_error(answer);
    return status;
}

static int refuse_version(cog_mcp_json_writer *answer, cog_mcp_text id, const char *requested) {
    begin_error(answer, id, unsupported_version, "Unsupported protocol version");
    cog_mcp_json_begin_object(answer, "data");
    cog_mcp_json_begin_list(answer, "supported");
    cog_mcp_json_write_string(answer, nullptr, newer_version);
    for (size_t i = 0; i < older_version_count; i++) cog_mcp_json_write_string(answer, nullptr, older_versions[i]);
    cog_mcp_json_end_list(answer);
    cog_mcp_json_write_string(answer, "requested", requested);
    cog_mcp_json_end_object(answer);
    end_error(answer);
    return 400;
}

// The game's name, with cog's version, since the protocol asks for one and the game gives none of its own.
static void write_server(cog_mcp_json_writer *answer, const char *name) {
    int number = core_api->get_version();
    char version[32];
    snprintf(version, sizeof version, "%d.%d.%d", number / 1000000, number / 1000 % 1000, number % 1000);
    cog_mcp_json_begin_object(answer, name);
    cog_mcp_json_write_string(answer, "name", cog_mcp_registered.name);
    cog_mcp_json_write_string(answer, "version", version);
    cog_mcp_json_end_object(answer);
}

// What the server can do, which is tools alone, and what the agent is told of the game.
static void write_offer(cog_mcp_json_writer *answer) {
    cog_mcp_json_begin_object(answer, "capabilities");
    cog_mcp_json_begin_object(answer, "tools");
    cog_mcp_json_end_object(answer);
    cog_mcp_json_end_object(answer);
    cog_mcp_json_write_string(answer, "instructions", cog_mcp_registered.instructions);
}

// What every result of the newer era has.
static void write_newer_fields(cog_mcp_json_writer *answer) {
    cog_mcp_json_write_string(answer, "resultType", "complete");
    cog_mcp_json_begin_object(answer, "_meta");
    write_server(answer, "io.modelcontextprotocol/serverInfo");
    cog_mcp_json_end_object(answer);
}

// Begins a result, which end_result ends.
static void begin_result(cog_mcp_json_writer *answer, cog_mcp_text id, bool is_newer) {
    begin_answer(answer, id);
    cog_mcp_json_begin_object(answer, "result");
    if (is_newer) write_newer_fields(answer);
}

static void end_result(cog_mcp_json_writer *answer) {
    cog_mcp_json_end_object(answer);
    cog_mcp_json_end_object(answer);
}

// Has the agent keep no copy, since the game may be another one the next time.
static void write_no_caching(cog_mcp_json_writer *answer) {
    cog_mcp_json_write_integer(answer, "ttlMs", 0);
    cog_mcp_json_write_string(answer, "cacheScope", "private");
}

// ---- requests

static void write_discovery(cog_mcp_json_writer *answer, cog_mcp_text) {
    cog_mcp_json_begin_list(answer, "supportedVersions"); // those with no handshake
    cog_mcp_json_write_string(answer, nullptr, newer_version);
    cog_mcp_json_end_list(answer);
    write_offer(answer);
    write_no_caching(answer);
}

static void write_handshake(cog_mcp_json_writer *answer, cog_mcp_text parameters) {
    char version[64];
    cog_mcp_json_copy_string(cog_mcp_json_get_field(parameters, "protocolVersion"), version, sizeof version);
    cog_mcp_json_write_string(answer, "protocolVersion", is_older_version(version) ? version : older_versions[0]);
    write_server(answer, "serverInfo");
    write_offer(answer);
}

static void write_nothing(cog_mcp_json_writer *, cog_mcp_text) {}

static void write_tools(cog_mcp_json_writer *answer, cog_mcp_text) {
    cog_mcp_json_begin_list(answer, "tools");
    cog_mcp_write_tools(answer);
    cog_mcp_json_end_list(answer);
}

static void write_newer_tools(cog_mcp_json_writer *answer, cog_mcp_text parameters) {
    write_no_caching(answer);
    write_tools(answer, parameters);
}

static const struct {
    const char *name;
    bool is_newer;
    void (*write_result)(cog_mcp_json_writer *answer, cog_mcp_text parameters); // its fields
} methods[] = {
    {"server/discover", true, write_discovery},
    {"tools/list", true, write_newer_tools},
    {"initialize", false, write_handshake},
    {"ping", false, write_nothing},
    {"tools/list", false, write_tools},
};

// ---- calls

// Writes what a tool answered, an object of JSON, or the text it failed with, as the text an agent reads: every era has
// it, and an agent given the object as structuredContent too would read it twice. After it comes the picture, NULL for
// none.
static int write_tool_result(cog_mcp_json_writer *answer, cog_mcp_text id, bool is_newer, bool has_failed,
                             cog_mcp_text text, const cog_mcp_picture *picture) {
    begin_result(answer, id, is_newer);
    cog_mcp_json_begin_list(answer, "content");
    cog_mcp_json_begin_object(answer, nullptr);
    cog_mcp_json_write_string(answer, "type", "text");
    cog_mcp_json_write_text(answer, "text", text);
    cog_mcp_json_end_object(answer);
    if (picture) {
        cog_mcp_json_begin_object(answer, nullptr);
        cog_mcp_json_write_string(answer, "type", "image");
        cog_mcp_json_write_string(answer, "mimeType", "image/png");
        cog_mcp_json_write_value(answer, "data", (cog_mcp_text){picture->base64, picture->base64_size});
        cog_mcp_json_end_object(answer);
    }
    cog_mcp_json_end_list(answer);
    if (has_failed) cog_mcp_json_write_bool(answer, "isError", true);
    end_result(answer);
    return 200;
}

// Opens the call a request makes of a tool, or answers why there is none.
static int open_call(const cog_mcp_request *request, cog_mcp_json_writer *answer, cog_mcp_text id, bool is_newer,
                     cog_mcp_text parameters, cog_mcp_open_call **call) {
    char name[cog_mcp_most_tool_name + 1], problem[1024];
    cog_mcp_json_copy_string(cog_mcp_json_get_field(parameters, "name"), name, sizeof name);
    if (is_newer && !is_same(request->name, name))
        return refuse(answer, id, 400, header_mismatch,
                      "Header mismatch: Mcp-Name must say what the body says");
    const cog_mcp_tool_desc *tool = cog_mcp_find_tool(name);
    if (!tool) {
        snprintf(problem, sizeof problem, "Unknown tool: %s", name);
        return refuse(answer, id, 200, invalid_parameters, problem);
    }
    cog_mcp_text object = cog_mcp_json_get_field(parameters, "arguments");
    cog_mcp_json_type type = cog_mcp_json_get_type(object);
    if (type == COG_MCP_JSON_NULL) object = (cog_mcp_text){};
    else if (type != COG_MCP_JSON_NONE && type != COG_MCP_JSON_OBJECT)
        return refuse(answer, id, 200, invalid_parameters, "arguments is not an object");
    cog_mcp_arguments arguments;
    if (!cog_mcp_arguments_read(&arguments, tool, object, problem, sizeof problem)) {
        cog_mcp_arguments_free(&arguments);
        return write_tool_result(answer, id, is_newer, true, (cog_mcp_text){problem, strlen(problem)}, nullptr);
    }
    *call = cog_mcp_call_open(tool, &arguments, id, is_newer);
    return 0;
}

int cog_mcp_protocol_answer_call(const cog_mcp_open_call *call, cog_mcp_json_writer *answer) {
    COG_ASSERT(cog_mcp_call_has_answer(call));
    cog_mcp_text text = {call->answer.ptr, call->answer.size};
    if (call->failure) text = (cog_mcp_text){call->failure, strlen(call->failure)};
    return write_tool_result(answer, (cog_mcp_text){call->request_id, call->request_id_size}, call->is_newer,
                             call->failure, text, call->picture.png && !call->failure ? &call->picture : nullptr);
}

int cog_mcp_protocol_answer(const cog_mcp_request *request, cog_mcp_json_writer *answer, cog_mcp_open_call **call) {
    cog_mcp_text message;
    const char *why = cog_mcp_json_read(request->body, &message);
    if (why) return refuse(answer, (cog_mcp_text){}, 400, parse_error, why);

    cog_mcp_text id = cog_mcp_json_get_field(message, "id");
    cog_mcp_json_type id_type = cog_mcp_json_get_type(id);
    bool has_id = id_type == COG_MCP_JSON_NUMBER || id_type == COG_MCP_JSON_STRING;
    char method[64], json_rpc[8];
    cog_mcp_text method_value = cog_mcp_json_get_field(message, "method");
    cog_mcp_json_copy_string(method_value, method, sizeof method);
    cog_mcp_json_copy_string(cog_mcp_json_get_field(message, "jsonrpc"), json_rpc, sizeof json_rpc);
    if (strcmp(json_rpc, "2.0") != 0 || cog_mcp_json_get_type(method_value) != COG_MCP_JSON_STRING ||
        (id.ptr && !has_id))
        return refuse(answer, has_id ? id : (cog_mcp_text){}, 400, invalid_request,
                      "the body is not one JSON-RPC 2.0 request or notification");
    if (!has_id) return 202; // a notification: none asks for anything here

    // The version is the message's own, else the header's, which agents of the older era send after the handshake.
    cog_mcp_text parameters = cog_mcp_json_get_field(message, "params");
    cog_mcp_text meta = cog_mcp_json_get_field(parameters, "_meta");
    cog_mcp_text own_version = cog_mcp_json_get_field(meta, "io.modelcontextprotocol/protocolVersion");
    char version[64];
    if (own_version.ptr) cog_mcp_json_copy_string(own_version, version, sizeof version);
    else if (request->protocol_version.ptr)
        snprintf(version, sizeof version, "%.*s", (int)request->protocol_version.size, request->protocol_version.ptr);
    else snprintf(version, sizeof version, "%s", older_versions[older_version_count - 1]);

    bool is_newer = strcmp(version, newer_version) == 0;
    if (!is_newer && !is_older_version(version)) return refuse_version(answer, id, version);
    if (is_newer) {
        cog_mcp_text abilities = cog_mcp_json_get_field(meta, "io.modelcontextprotocol/clientCapabilities");
        if (!own_version.ptr || cog_mcp_json_get_type(abilities) != COG_MCP_JSON_OBJECT)
            return refuse(answer, id, 400, invalid_parameters,
                          "_meta lacks io.modelcontextprotocol/protocolVersion or "
                          "io.modelcontextprotocol/clientCapabilities");
        if (!is_same(request->protocol_version, version) || !is_same(request->method, method))
            return refuse(answer, id, 400, header_mismatch,
                          "Header mismatch: MCP-Protocol-Version and Mcp-Method must say what the body says");
    }
    if (strcmp(method, "tools/call") == 0) return open_call(request, answer, id, is_newer, parameters, call);
    for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
        if (methods[i].is_newer != is_newer || strcmp(methods[i].name, method) != 0) continue;
        begin_result(answer, id, is_newer);
        methods[i].write_result(answer, parameters);
        end_result(answer);
        return 200;
    }
    return refuse(answer, id, is_newer ? 404 : 200, unknown_method, "Method not found");
}
