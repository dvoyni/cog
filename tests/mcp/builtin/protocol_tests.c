// MCP's protocol, spoken by the tests' own client: the requests Claude Code, Codex and Gemini CLI really send, in both
// eras, what is wrong with a message told as the protocol asks, and a message cut off or broken at any byte
// (architecture.md, MCP: The server, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/mcp.h"
#include "mcp/game.h"

// ---- Requests

#define HOST "Host: 127.0.0.1:7654\r\n"
#define NEWER_HEADERS(method) HOST "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: " method "\r\n"
#define META "\"io.modelcontextprotocol/"
#define NEWER_META META "protocolVersion\":\"2026-07-28\"," META "clientCapabilities\":{}"
#define NEWER_BODY(method) MESSAGE("1", method, ",\"params\":{\"_meta\":{" NEWER_META "}}")
#define MESSAGE(id, method, rest) "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"method\":\"" method "\"" rest "}"

// Recorded from Claude Code 2.1.355 and Codex 0.180.0-alpha.5, the port alone changed. Gemini CLI 0.74.1's are written
// from its source and its SDK's, 1.32.2: its wrapper of the SDK's transport loses the version's header.
#define CLAUDE_HEADERS                                                                                                 \
    "Accept: application/json, text/event-stream\r\nAccept-Encoding: identity\r\nContent-Type: application/json\r\n"   \
    "User-Agent: claude-code/2.1.355 (sdk-cli)\r\n"
#define CLAUDE_NEWER_HEADERS(method)                                                                                   \
    CLAUDE_HEADERS "mcp-method: " method "\r\nmcp-protocol-version: 2026-07-28\r\nConnection: keep-alive\r\n" HOST
#define CLAUDE_OLDER_HEADERS CLAUDE_HEADERS "mcp-protocol-version: 2025-11-25\r\nConnection: keep-alive\r\n" HOST
#define CLAUDE_INFO                                                                                                    \
    "{\"name\":\"claude-code\",\"title\":\"Claude Code\",\"version\":\"2.1.355\",\"description\":\"Anthropic's "       \
    "agentic coding tool\",\"websiteUrl\":\"https://claude.com/claude-code\"}"
#define CLAUDE_ABILITIES "{\"roots\":{\"listChanged\":true},\"elicitation\":{\"form\":{},\"url\":{}}}"
#define CLAUDE_PARAMS                                                                                                  \
    "\"params\":{\"_meta\":{" META "protocolVersion\":\"2026-07-28\"," META "clientInfo\":" CLAUDE_INFO "," META       \
    "clientCapabilities\":" CLAUDE_ABILITIES "}}"
#define CLAUDE_DISCOVERY                                                                                               \
    "{\"jsonrpc\":\"2.0\",\"id\":\"server-discover-probe-1\",\"method\":\"server/discover\"," CLAUDE_PARAMS "}"

#define CODEX_AGENT "user-agent: codex-mcp-client/0.180.0-alpha.5\r\n"
#define CODEX_HEADERS                                                                                                  \
    "accept: text/event-stream, application/json\r\ncontent-type: application/json\r\naccept-encoding: zstd,gzip\r\n"  \
    "host: 127.0.0.1:7654\r\n"
#define CODEX_NEWER_HEADERS(method)                                                                                    \
    CODEX_AGENT "mcp-protocol-version: 2026-07-28\r\nmcp-method: " method "\r\n" CODEX_HEADERS
#define CODEX_OLDER_HEADERS CODEX_AGENT "mcp-protocol-version: 2025-06-18\r\n" CODEX_HEADERS
#define CODEX_INFO "{\"name\":\"codex-mcp-client\",\"title\":\"Codex\",\"version\":\"0.180.0-alpha.5\"}"
#define CODEX_ABILITIES "{\"elicitation\":{\"form\":{},\"url\":{}}}"
#define CODEX_META                                                                                                     \
    META "protocolVersion\":\"2026-07-28\"," META "clientInfo\":" CODEX_INFO "," META                                  \
    "clientCapabilities\":" CODEX_ABILITIES

#define GEMINI_HEADERS                                                                                                 \
    HOST "connection: keep-alive\r\naccept: application/json, text/event-stream\r\ncontent-type: application/json\r\n" \
    "accept-language: *\r\nsec-fetch-mode: cors\r\nuser-agent: node\r\naccept-encoding: gzip, deflate\r\n"

// ---- Answers, in which the first %s is cog's version and the second the instructions

#define ANSWER(id, result) "{\"jsonrpc\":\"2.0\",\"id\":" id ",\"result\":{" result "}}"
#define SERVER "{\"name\":\"the tests' game\",\"version\":\"%s\"}"
#define OFFER "\"capabilities\":{\"tools\":{}},\"instructions\":%s"
#define NEWER_ANSWER(id, result)                                                                                       \
    ANSWER(id, "\"resultType\":\"complete\",\"_meta\":{" META "serverInfo\":" SERVER "}," result)
#define NO_CACHING "\"ttlMs\":0,\"cacheScope\":\"private\""
#define DISCOVERY(id) NEWER_ANSWER(id, "\"supportedVersions\":[\"2026-07-28\"]," OFFER "," NO_CACHING)
#define HANDSHAKE(id, version) ANSWER(id, "\"protocolVersion\":\"" version "\",\"serverInfo\":" SERVER "," OFFER)
#define ERROR(id, code) "{\"jsonrpc\":\"2.0\"," id "\"error\":{\"code\":" code ",\"message\":\""
#define UNKNOWN_VERSION(requested)                                                                                     \
    ERROR("\"id\":1,", "-32022")                                                                                       \
    "Unsupported protocol version\",\"data\":{\"supported\":[\"2026-07-28\",\"2025-11-25\",\"2025-06-18\","            \
    "\"2025-03-26\"],\"requested\":\"" requested "\"}}}"
#define BROKEN ERROR("", "-32700") "the text is not JSON"

static const struct {
    const char *what, *headers, *body;
    int status;
    const char *answer; // how the body begins; "" for none
} exchanges[] = {
    {"Claude Code asks what there is", CLAUDE_NEWER_HEADERS("server/discover"), CLAUDE_DISCOVERY, 200,
     DISCOVERY("\"server-discover-probe-1\"")},
    {"Claude Code lists", CLAUDE_NEWER_HEADERS("tools/list"),
     "{\"method\":\"tools/list\",\"jsonrpc\":\"2.0\",\"id\":0," CLAUDE_PARAMS "}", 200,
     NEWER_ANSWER("0", NO_CACHING ",\"tools\":[]")},
    {"Claude Code shakes hands", CLAUDE_HEADERS "Connection: keep-alive\r\n" HOST,
     "{\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":" CLAUDE_ABILITIES
     ",\"clientInfo\":" CLAUDE_INFO "},\"jsonrpc\":\"2.0\",\"id\":0}",
     200, HANDSHAKE("0", "2025-11-25")},
    {"Claude Code is ready", CLAUDE_OLDER_HEADERS, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
     202, ""},
    {"Claude Code lists after a handshake", CLAUDE_OLDER_HEADERS,
     "{\"method\":\"tools/list\",\"jsonrpc\":\"2.0\",\"id\":1}", 200, ANSWER("1", "\"tools\":[]")},
    {"Codex asks what there is", CODEX_NEWER_HEADERS("server/discover"),
     MESSAGE("0", "server/discover", ",\"params\":{\"_meta\":{" CODEX_META "}}"), 200, DISCOVERY("0")},
    {"Codex lists", CODEX_NEWER_HEADERS("tools/list"),
     MESSAGE("1", "tools/list", ",\"params\":{\"_meta\":{" CODEX_META ",\"progressToken\":0}}"), 200,
     NEWER_ANSWER("1", NO_CACHING ",\"tools\":[]")},
    {"Codex shakes hands", CODEX_AGENT CODEX_HEADERS,
     MESSAGE("0", "initialize",
             ",\"params\":{\"protocolVersion\":\"2025-06-18\",\"capabilities\":" CODEX_ABILITIES
             ",\"clientInfo\":" CODEX_INFO "}"),
     200, HANDSHAKE("0", "2025-06-18")},
    {"Codex is ready", CODEX_OLDER_HEADERS, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", 202, ""},
    {"Codex lists after a handshake", CODEX_OLDER_HEADERS,
     MESSAGE("1", "tools/list", ",\"params\":{\"_meta\":{\"progressToken\":0}}"), 200, ANSWER("1", "\"tools\":[]")},
    {"Gemini CLI shakes hands", GEMINI_HEADERS,
     "{\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"roots\":"
     "{\"listChanged\":true}},\"clientInfo\":{\"name\":\"gemini-cli-mcp-client\",\"version\":\"0.74.1\"}},"
     "\"jsonrpc\":\"2.0\",\"id\":0}",
     200, HANDSHAKE("0", "2025-11-25")},
    {"Gemini CLI is ready", GEMINI_HEADERS, "{\"method\":\"notifications/initialized\",\"jsonrpc\":\"2.0\"}", 202, ""},
    {"Gemini CLI lists", GEMINI_HEADERS, "{\"method\":\"tools/list\",\"params\":{},\"jsonrpc\":\"2.0\",\"id\":1}", 200,
     ANSWER("1", "\"tools\":[]")},

    {"a ping", HOST, MESSAGE("1", "ping", ""), 200, ANSWER("1", "")},
    {"an id with a fraction", HOST, MESSAGE("-0.50e+10", "ping", ""), 200, ANSWER("-0.50e+10", "")},
    {"an id with escapes", HOST, MESSAGE("\"\\u00e9\\\"\\\\\\/ \xc3\xa9\xf0\x9f\x98\x80\"", "ping", ""), 200,
     ANSWER("\"\\u00e9\\\"\\\\\\/ \xc3\xa9\xf0\x9f\x98\x80\"", "")},
    {"an empty id", HOST, MESSAGE("\"\"", "ping", ""), 200, ANSWER("\"\"", "")},
    {"spaces and escapes everywhere", HOST,
     " \r\n{ \"\\u006Aso\\u006erpc\" :\t\"2.0\" , \"a\" : [ ] , \"id\" : 1 ,\n\"method\":\"p\\u0069ng\" } ", 200,
     ANSWER("1", "")},
    {"an older version it lacks", HOST, MESSAGE("1", "initialize", ",\"params\":{\"protocolVersion\":\"2024-11-05\"}"),
     200, HANDSHAKE("1", "2025-11-25")},
    {"the newer era's version in a handshake", HOST,
     MESSAGE("1", "initialize", ",\"params\":{\"protocolVersion\":\"2026-07-28\"}"), 200, HANDSHAKE("1", "2025-11-25")},
    {"a handshake with no version", HOST, MESSAGE("1", "initialize", ""), 200, HANDSHAKE("1", "2025-11-25")},

    {"an unknown method", HOST, MESSAGE("1", "resources/list", ""), 200, ERROR("\"id\":1,", "-32601")},
    {"the newer era's method in an older one", HOST, MESSAGE("1", "server/discover", ""), 200,
     ERROR("\"id\":1,", "-32601")},
    {"the newer era's unknown method", NEWER_HEADERS("ping"), NEWER_BODY("ping"), 404, ERROR("\"id\":1,", "-32601")},
    {"another version in the header", HOST "MCP-Protocol-Version: 1900-01-01\r\n", MESSAGE("1", "tools/list", ""), 400,
     UNKNOWN_VERSION("1900-01-01")},
    {"another version in the body", NEWER_HEADERS("tools/list"),
     MESSAGE("1", "tools/list",
             ",\"params\":{\"_meta\":{" META "protocolVersion\":\"\\ud83d\\ude00\\ud83d\\t\\u00e9\\u20ac\"}}"),
     400, UNKNOWN_VERSION("\xf0\x9f\x98\x80\xef\xbf\xbd\\u0009\xc3\xa9\xe2\x82\xac")},
    {"no version in the body", NEWER_HEADERS("tools/list"), MESSAGE("1", "tools/list", ",\"params\":{\"_meta\":{}}"),
     400, ERROR("\"id\":1,", "-32602")},
    {"no abilities in the body", NEWER_HEADERS("tools/list"),
     MESSAGE("1", "tools/list", ",\"params\":{\"_meta\":{" META "protocolVersion\":\"2026-07-28\"}}"), 400,
     ERROR("\"id\":1,", "-32602")},
    {"no headers of the newer era's", HOST, NEWER_BODY("tools/list"), 400, ERROR("\"id\":1,", "-32020")},
    {"no version in the headers", HOST "Mcp-Method: tools/list\r\n", NEWER_BODY("tools/list"), 400,
     ERROR("\"id\":1,", "-32020")},
    {"an older version in the headers", HOST "MCP-Protocol-Version: 2025-11-25\r\nMcp-Method: tools/list\r\n",
     NEWER_BODY("tools/list"), 400, ERROR("\"id\":1,", "-32020")},
    {"another method in the headers", NEWER_HEADERS("server/discover"), NEWER_BODY("tools/list"), 400,
     ERROR("\"id\":1,", "-32020")},
    {"a method in other letters in the headers", NEWER_HEADERS("Tools/List"), NEWER_BODY("tools/list"), 400,
     ERROR("\"id\":1,", "-32020")},

    {"a notification it does not know", HOST, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\"}", 202, ""},
    {"no method", HOST, "{\"jsonrpc\":\"2.0\",\"id\":1}", 400, ERROR("\"id\":1,", "-32600")},
    {"no JSON-RPC version", HOST, "{\"id\":1,\"method\":\"ping\"}", 400, ERROR("\"id\":1,", "-32600")},
    {"an id that is none", HOST, MESSAGE("null", "ping", ""), 400, ERROR("", "-32600")},
    {"several messages", HOST, "[" MESSAGE("1", "ping", "") "]", 400, ERROR("", "-32600")},
    {"a word", HOST, "true", 400, ERROR("", "-32600")},

    {"nothing", HOST, "", 400, BROKEN},
    {"two values", HOST, "{} {}", 400, BROKEN},
    {"a comma too many", HOST, "[1,]", 400, BROKEN},
    {"a field with no name", HOST, "{1:2}", 400, BROKEN},
    {"a number that begins with 0", HOST, "01", 400, BROKEN},
    {"a number with no fraction", HOST, "1.", 400, BROKEN},
    {"a number with no exponent", HOST, "1e+", 400, BROKEN},
    {"another escape", HOST, "\"\\x41\"", 400, BROKEN},
    {"an escape cut short", HOST, "\"\\u00e\"", 400, BROKEN},
    {"a string that ends in an escape", HOST, "\"\\\"", 400, BROKEN},
    {"a line break in a string", HOST, "\"\n\"", 400, BROKEN},
    {"a byte that is not UTF-8", HOST, "\"\xff\"", 400, BROKEN},
    {"a character written too long", HOST, "\"\xc0\xaf\"", 400, BROKEN},
    {"half a surrogate pair", HOST, "\"\xed\xa0\x80\"", 400, BROKEN},
};

static int post(client *agent, const char *headers, const char *body, size_t body_size) {
    char request[4096];
    int head_size =
        snprintf(request, sizeof request, "POST /mcp HTTP/1.1\r\n%sContent-Length: %zu\r\n\r\n", headers, body_size);
    memcpy(request + head_size, body, body_size);
    return ask(agent, request, (size_t)head_size + body_size);
}

TEST_WITH_MCP(a_message_is_answered_as_its_era_asks) {
    int number = core_api->get_version();
    char version[32];
    snprintf(version, sizeof version, "%d.%d.%d", number / 1000000, number / 1000 % 1000, number % 1000);
    cog_mcp_json_writer writer = {};
    cog_mcp_json_write_string(&writer, nullptr, cog_mcp_registered.instructions);
    char instructions[2048];
    snprintf(instructions, sizeof instructions, "%.*s", (int)writer.size, writer.ptr);
    core_api->free(writer.ptr);

    client agent; // one for all, since none of them ends the connection
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof exchanges / sizeof *exchanges; i++) {
        int status = post(&agent, exchanges[i].headers, exchanges[i].body, strlen(exchanges[i].body));
        char expected[4096];
        snprintf(expected, sizeof expected, exchanges[i].answer, version, instructions);
        bool is_same = *expected ? strncmp(expected, agent.body, strlen(expected)) == 0 : !*agent.body;
        if (status != exchanges[i].status || !is_same)
            printf("%s: %d %s\nin place of: %d %s\n", exchanges[i].what, status, agent.body, exchanges[i].status,
                   expected);
    }
}

// 64 lists inside one another are read, and one more is refused, as a body full of them is.
TEST_WITH_MCP(a_message_nested_too_deep_is_refused) {
    static const struct {
        int depth, status;
        const char *answer;
    } bodies[] = {
        {64, 400, ERROR("", "-32600")},
        {65, 400, ERROR("", "-32700") "the JSON is nested deeper than 64"},
        {1000, 400, ERROR("", "-32700") "the JSON is nested deeper than 64"},
    };
    client agent;
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof bodies / sizeof *bodies; i++) {
        char body[2000];
        memset(body, '[', (size_t)bodies[i].depth);
        memset(body + bodies[i].depth, ']', (size_t)bodies[i].depth);
        CHECK_EQ_INT(bodies[i].status, post(&agent, HOST, body, (size_t)bodies[i].depth * 2));
        CHECK_EQ_INT(0, strncmp(bodies[i].answer, agent.body, strlen(bodies[i].answer)));
    }
}

TEST_WITH_MCP(a_message_cut_off_or_broken_at_any_byte_is_answered_in_json) {
    static const char message[] = CLAUDE_DISCOVERY;
    constexpr size_t size = sizeof message - 1;
    client agent;
    CHECK(open_client(&agent, port));
    CHECK_EQ_INT(200, post(&agent, CLAUDE_NEWER_HEADERS("server/discover"), message, size));
    int64_t live = test_allocations.live;
    for (size_t at = 0; at < size; at++) {
        CHECK_EQ_INT(400, post(&agent, CLAUDE_NEWER_HEADERS("server/discover"), message, at));
        CHECK_EQ_INT(0, strncmp(BROKEN, agent.body, strlen(BROKEN)));
        static const char broken_bytes[] = {0, '"', '\\', '{', ']', ',', '1', (char)0xe2};
        for (size_t i = 0; i < sizeof broken_bytes; i++) {
            char body[size];
            memcpy(body, message, size);
            body[at] = broken_bytes[i];
            int status = post(&agent, CLAUDE_NEWER_HEADERS("server/discover"), body, size);
            cog_mcp_text value;
            const char *why = cog_mcp_json_read((cog_mcp_text){agent.body, strlen(agent.body)}, &value);
            if ((status != 200 && status != 202 && status != 400) || (why && status != 202))
                printf("byte %zu made %d: %d %s\n", at, broken_bytes[i], status, agent.body);
        }
    }
    CHECK_EQ_INT(live, test_allocations.live);
}

// Text of the game's that is no UTF-8, as one cut inside a character, still makes an answer an agent can read.
TEST(text_that_is_not_utf8_is_written_as_json) {
    cog_mcp_json_writer writer = {};
    cog_mcp_json_begin_list(&writer, nullptr);
    cog_mcp_json_write_string(&writer, nullptr, "caf\xc3");
    cog_mcp_json_write_string(&writer, nullptr, "\xe2\x82 \xf5\"\\\n");
    cog_mcp_json_end_list(&writer);
    static const char expected[] = "[\"caf\\ufffd\",\"\\ufffd\\ufffd \\ufffd\\u0022\\u005c\\u000a\"]";
    CHECK_EQ_UINT(sizeof expected - 1, writer.size);
    CHECK_EQ_INT(0, memcmp(expected, writer.ptr, writer.size));
    core_api->free(writer.ptr);
}

#endif
