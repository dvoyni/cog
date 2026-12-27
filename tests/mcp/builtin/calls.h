// What the tests that call a tool share: a call's request, and its answer read (architecture.md, MCP: Offering a tool).

#pragma once

#include "mcp/builtin/mcp.h"
#include "mcp/client.h"

#define HOST "Host: 127.0.0.1:7654\r\n"
#define REQUEST(id, method, parameters)                                                                                \
    "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\",\"params\":{" parameters "}}"
#define CALL(parameters) REQUEST("1", "tools/call", parameters)

// Sends a call of a tool without waiting for its answer.
static inline void send_call(client *agent, const char *tool, const char *arguments) {
    char body[2048];
    int size = snprintf(body, sizeof body, CALL("\"name\":\"%s\",\"arguments\":{%s}"), tool, arguments);
    send_post(agent, HOST, body, (size_t)size);
}

// The value a text of JSON is, or none where it is no JSON.
static inline cog_json open_json(const char *text) {
    cog_json value;
    cog_mcp_json_open((cog_bytes){text, strlen(text)}, &value);
    return value;
}

// What an answer says of the call: the tool's object or its error's text, which *has_failed tells, or the body itself
// where the protocol refused it.
static inline const char *read_result(const client *agent, bool *has_failed) {
    static char text[sizeof agent->body];
    cog_json result = cog_mcp_json_find_field(open_json(agent->body), "result");
    cog_json content = cog_mcp_json_find_field(result, "content");
    cog_json has_error = cog_mcp_json_find_field(result, "isError");
    *has_failed = cog_json_get_type(&has_error) != COG_JSON_NONE;
    if (cog_json_get_type(&content) == COG_JSON_NONE) return agent->body;
    cog_json_begin_array(&content);
    cog_json_take_item(&content);
    cog_mcp_json_copy_string(cog_mcp_json_find_field(content, "text"), text, sizeof text);
    return text;
}
