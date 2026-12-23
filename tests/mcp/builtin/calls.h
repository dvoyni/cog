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

// What an answer says of the call: the tool's object or its error's text, which *has_failed tells, or the body itself
// where the protocol refused it.
static inline const char *read_result(const client *agent, bool *has_failed) {
    static char text[sizeof agent->body];
    cog_mcp_text body, content, name, block;
    const char *why = cog_mcp_json_read((cog_mcp_text){agent->body, strlen(agent->body)}, &body);
    cog_mcp_text result = cog_mcp_json_get_field(body, "result");
    content = cog_mcp_json_get_field(result, "content");
    *has_failed = cog_mcp_json_get_field(result, "isError").ptr;
    if (why || !content.ptr) return agent->body;
    cog_mcp_json_take_next(&content, &name, &block);
    cog_mcp_json_copy_string(cog_mcp_json_get_field(block, "text"), text, sizeof text);
    return text;
}
