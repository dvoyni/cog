// MCP's server, called over localhost by the tests' own client: what it answers and refuses, a request broken or cut
// off at any byte, several connections at once, and its port taken, given back and listened on again (architecture.md,
// MCP: The server, and Testing).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "mcp/api.h" // which stops a tool with no MCP
#include "mcp/builtin/mcp.h"
#include "mcp/game.h"

#define POST(headers, body) "POST /mcp HTTP/1.1\r\nHost: localhost\r\n" headers "\r\n" body
#define PING "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}"
#define PING_LENGTH "Content-Length: 40\r\n"
static_assert(sizeof PING - 1 == 40);
#define FROM_HOST(host) "POST /mcp HTTP/1.1\r\n" host PING_LENGTH "\r\n" PING

// A POST the server takes, and what it answers.
static const char whole[] = POST(PING_LENGTH, PING);
constexpr int taken = 200;

static const struct {
    const char *what, *request;
    int status;
    bool is_last; // the connection ends after it
} answers[] = {
    {"a POST", whole, taken},
    {"no body", POST("", ""), 400},
    {"an agent's headers", POST("Accept: application/json, text/event-stream\r\ncontent-length:\t40 \r\n", PING),
     taken},
    {"the last request", POST("Connection: Keep-Alive, Close\r\n" PING_LENGTH, PING), taken, true},
    {"HTTP/1.0", "POST / HTTP/1.0\r\nHost: localhost\r\n" PING_LENGTH "\r\n" PING, taken, true},
    {"a GET", "GET /mcp HTTP/1.1\r\nHost: localhost\r\n\r\n", 405, true},
    {"a DELETE", "DELETE /mcp HTTP/1.1\r\nHost: localhost\r\n\r\n", 405, true},
    {"127.0.0.1", FROM_HOST("Host: 127.0.0.1:7654\r\n"), taken},
    {"another port", FROM_HOST("HOST: LocalHost:1\r\n"), taken},
    {"IPv6's", FROM_HOST("Host: [::1]:7654\r\n"), taken},
    {"another machine", FROM_HOST("Host: game.example:7654\r\n"), 403, true},
    {"a name that begins as this one", FROM_HOST("Host: localhost.game.example\r\n"), 403, true},
    {"a name in the port's place", FROM_HOST("Host: 127.0.0.1:7654.game.example\r\n"), 403, true},
    {"another machine's GET", "GET / HTTP/1.1\r\nHost: game.example\r\n\r\n", 403, true},
    {"no Host", FROM_HOST(""), 400, true},
    {"two Hosts", FROM_HOST("Host: localhost\r\nHost: localhost\r\n"), 400, true},
    {"a page's Origin", POST("Origin: https://game.example\r\n", ""), 403, true},
    {"this machine's Origin", POST("Origin: http://localhost:7654\r\n", ""), 403, true},
    {"no page's Origin", POST("origin: null\r\n", ""), 403, true},
    {"a body too large", POST("Content-Length: 1048577\r\n", ""), 413, true},
    {"a length past any number", POST("Content-Length: 99999999999999999999999999\r\n", ""), 413, true},
    {"a length that is none", POST("Content-Length: -2\r\n", "{}"), 400, true},
    {"two lengths", POST("Content-Length: 2\r\nContent-Length: 2\r\n", "{}"), 400, true},
    {"a body in chunks", POST("Transfer-Encoding: chunked\r\n", "2\r\n{}\r\n0\r\n\r\n"), 411, true},
    {"no HTTP", "hello\r\n\r\n", 400, true},
    {"HTTP/2", "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", 400, true},
    {"a folded header", POST("X-Note: one\r\n two\r\n", ""), 400, true},
    {"a header with no colon", POST("X-Note\r\n", ""), 400, true},
};

TEST_WITH_MCP(a_request_is_answered_or_refused) {
    for (size_t i = 0; i < sizeof answers / sizeof *answers; i++) {
        client agent;
        CHECK(open_client(&agent, port));
        int status = ask(&agent, answers[i].request, strlen(answers[i].request));
        // Another on the same connection is answered too, unless the first ended it.
        int next_status = ask(&agent, whole, sizeof whole - 1);
        close_socket(agent.socket);
        if (status != answers[i].status || next_status != (answers[i].is_last ? -1 : taken))
            printf("%s: %d, then %d\n", answers[i].what, status, next_status);
    }
}

TEST_WITH_MCP(a_request_cut_off_or_broken_at_any_byte_harms_nothing) {
    constexpr size_t size = sizeof whole - 1;
    client kept;
    CHECK(open_client(&kept, port));
    for (size_t at = 0; at < size; at++) {
        // In two parts, it is answered once, after the second.
        CHECK_EQ_UINT(at, at ? send_some(&kept, whole, at) : 0);
        CHECK(platform_api->test_step());
        receive_some(&kept);
        CHECK_EQ_UINT(0, kept.received_size);
        CHECK_EQ_INT(taken, ask(&kept, whole + at, size - at));

        // Cut off there, or with that byte broken, and then hung up.
        static const char broken_bytes[] = {0, '\n', '\r', ' ', ':', '9', (char)0xff};
        for (size_t i = 0; i <= sizeof broken_bytes; i++) {
            char bytes[size];
            memcpy(bytes, whole, size);
            if (i > 0) bytes[at] = broken_bytes[i - 1];
            client agent;
            CHECK(open_client(&agent, port));
            send_some(&agent, bytes, i > 0 ? size : at);
            if (i % 2) CHECK(platform_api->test_step());
            close_socket(agent.socket);
        }
    }
    CHECK_EQ_INT(taken, ask(&kept, whole, size));
    close_socket(kept.socket);
}

// A head and a body that never end are refused, however much of them comes, and the largest body is taken.
TEST_WITH_MCP(a_request_may_be_as_large_as_the_limits_and_no_larger) {
    static char bytes[cog_mcp_most_head + cog_mcp_most_body];
    memset(bytes, ' ', sizeof bytes);
    client agent;
    CHECK(open_client(&agent, port));
    int head_size = sprintf(bytes, POST("Content-Length: %zu\r\n", PING), cog_mcp_most_body) - (int)strlen(PING);
    bytes[head_size + (int)strlen(PING)] = ' ';
    CHECK_EQ_INT(taken, ask(&agent, bytes, (size_t)head_size + cog_mcp_most_body));

    // The body is sent once the server says so, as curl does with a large one.
    static const char head[] = POST(PING_LENGTH "Expect: 100-continue\r\n", "");
    CHECK_EQ_INT(100, ask(&agent, head, sizeof head - 1));
    CHECK_EQ_INT(taken, ask(&agent, PING, strlen(PING)));

    memset(bytes, 'x', sizeof bytes);
    head_size = sprintf(bytes, "POST / HTTP/1.1\r\nX-Note: ");
    bytes[head_size] = 'x';
    CHECK_EQ_INT(431, ask(&agent, bytes, sizeof bytes));
    close_socket(agent.socket);
}

// More connections than the server has places for, each with half a request, hold up neither one another nor a new one.
TEST_WITH_MCP(connections_left_open_hold_up_nobody) {
    static client silent[40];
    constexpr size_t half = sizeof whole / 2;
    for (size_t i = 0; i < sizeof silent / sizeof *silent; i++) {
        CHECK(open_client(&silent[i], port));
        send_some(&silent[i], whole, half);
        CHECK(platform_api->test_step());
        client agent;
        CHECK(open_client(&agent, port));
        CHECK_EQ_INT(taken, ask(&agent, whole, sizeof whole - 1));
        close_socket(agent.socket);
    }
    // The newest is still there, and goes on where it stopped.
    client *newest = &silent[sizeof silent / sizeof *silent - 1];
    CHECK_EQ_INT(taken, ask(newest, whole + half, sizeof whole - 1 - half));
}

// An agent that hangs up with answers still to be sent: the write that finds it gone raises no signal.
TEST_WITH_MCP(an_agent_that_hangs_up_before_its_answers_ends_nothing) {
    for (int i = 0; i < 10; i++) {
        client agent;
        CHECK(open_client(&agent, port));
        for (int sent = 0; sent < 5; sent++) send_some(&agent, whole, sizeof whole - 1);
        close_socket(agent.socket);
        for (int step = 0; step < 5; step++) CHECK(platform_api->test_step());
    }
    client agent;
    CHECK(open_client(&agent, port));
    CHECK_EQ_INT(taken, ask(&agent, whole, sizeof whole - 1));
}

TEST_WITH_MCP(nothing_is_allocated_in_a_frame_while_no_agent_calls) {
    client agent;
    CHECK(open_client(&agent, port));
    CHECK_EQ_INT(taken, ask(&agent, whole, sizeof whole - 1)); // and stays connected, as agents do
    CHECK(platform_api->test_step());
    int64_t allocs = test_allocations.allocs, reallocs = test_allocations.reallocs;
    for (int step = 0; step < 10; step++) CHECK(platform_api->test_step());
    CHECK_EQ_INT(allocs, test_allocations.allocs);
    CHECK_EQ_INT(reallocs, test_allocations.reallocs);
}

// ---- the port

static client_socket holder; // of the port, another program's
static double now;           // core's time, which the server tries the port by

static double get_time_now(void) {
    return now;
}

// Whether the server listens again a frame after it stopped.
static bool is_listening_again(client *agent) {
    if (!platform_api->test_step()) return false;
    bool is_open = open_client(agent, port);
#if defined(_WIN32)
    // Windows may keep the port until the last run's connections are gone.
    while (!is_open && platform_api->test_step()) {
        now++;
        is_open = open_client(agent, port);
    }
#endif
    return is_open;
}

static int free_port_and_ask(void *) {
    client agent;
    for (int second = 0; second < 5; second++, now++)
        if (!platform_api->test_step()) return 1;
    close_socket(holder);
    now -= 0.5; // half a second after the last try
    if (!platform_api->test_step() || open_client(&agent, port)) return 2;
    now += 0.5;
    if (!platform_api->test_step() || !open_client(&agent, port)) return 3;
    // The server closes this one first, so the system keeps the port's connection for a while.
    static const char last[] = POST("Connection: close\r\n" PING_LENGTH, PING);
    if (ask(&agent, last, sizeof last - 1) != taken || ask(&agent, whole, sizeof whole - 1) != -1) return 4;
    close_socket(agent.socket);
    // The game suspended, then the game started again on its port: each time, it listens from the next frame.
    static const cog_plugin_phase phases[] = {COG_PLUGIN_SUSPEND, COG_PLUGIN_SHUTDOWN};
    for (size_t i = 0; i < 2; i++) {
        if (!platform_api->test_step()) return 1;
        cog_plugin_run_phase(phases[i], 0);
        if (open_client(&agent, port)) return 5;
        if (!is_listening_again(&agent) || ask(&agent, whole, sizeof whole - 1) != taken) return 6;
        close_socket(agent.socket);
    }
    return 0;
}

TEST_CHILD(tries_a_taken_port) {
    holder = listen_on_free_port(&port);
    compose_with_mcp();
    test_allocations_api.get_time = get_time_now;
    core_api->set_log_level(COG_LOG_INFO);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, free_port_and_ask, nullptr));
}

static int count_text(const char *in, const char *text) {
    int count = 0;
    for (const char *at = in; (at = strstr(at, text)); at++) count++;
    return count;
}

TEST(a_taken_port_is_named_once_tried_again_and_listened_on_once_free) {
    struct test_child child;
    SPAWN(tries_a_taken_port, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_INT(1, count_text(child.output, "ERROR: mcp: no agent can attach, since port "));
    CHECK_EQ_INT(1, count_text(child.output, "ERROR"));
    // Once free, after the suspend and after the restart.
    CHECK_EQ_INT(3, count_text(child.output, "mcp: the tests' game listens for agents on http://127.0.0.1:"));
}

// ---- registering

TEST_CHILD(registers_with_no_name) {
    cog_core_builtin_register();
    test_get_apis();
    cog_mcp_builtin_register(0, nullptr, "It has no rules.");
    cog_mcp_builtin_register(0, "", nullptr);
    CHECK_EQ_STR("cog_mcp_builtin_register: name is empty", core_api->get_last_error());
    CHECK(!cog_mcp_registered.name);
    char name[] = "the tests' game";
    cog_mcp_builtin_register(0, name, nullptr);
    name[0] = 'T'; // the game's own again
    CHECK_EQ_INT(7654, cog_mcp_registered.port);
    CHECK_EQ_STR("the tests' game", cog_mcp_registered.name);

    // What cog says of any game comes before what the game says of itself.
    char own[1024];
    snprintf(own, sizeof own, "%s", cog_mcp_registered.instructions);
    cog_mcp_builtin_register(0, name, "It has no rules.");
    CHECK(*own);
    CHECK_EQ_INT(0, strncmp(own, cog_mcp_registered.instructions, strlen(own)));
    CHECK_EQ_STR("It has no rules.", cog_mcp_registered.instructions + strlen(own));
}

TEST(mcp_is_registered_over_core_alone_with_a_name_it_copies) {
    struct test_child child;
    SPAWN(registers_with_no_name, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_INT(1, count_text(child.output, "cog_mcp_builtin_register: name is NULL"));
}

TEST_CHILD(registers_a_tool_with_no_mcp) {
    cog_core_builtin_register();
    mcp_api->tool_register(&(cog_mcp_tool_desc){});
}

TEST(a_tool_registered_with_no_mcp_stops_the_game_naming_it) {
    struct test_child child;
    SPAWN(registers_a_tool_with_no_mcp, &child);
    CHECK(child.exit_code != 0);
    CHECK(strstr(child.output, "FATAL: a tool requires cog.mcp, which is not registered"));
}

#else

static bool never_call(void *, void *, cog_mcp_call) {
    printf("a tool is called on the web\n");
    return true;
}

static int step_with_mcp(void *) {
    core_api->set_log_level(COG_LOG_FATAL);
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = "late_tool", .description = "", .call = never_call});
    bool is_refused = strstr(core_api->get_last_error(), "late_tool: the loop runs");
    return is_refused && platform_api->test_step() ? 0 : 1;
}

TEST_CHILD(registers_mcp_on_the_web) {
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_mcp_builtin_register(0, "the tests' game", nullptr);
    test_get_apis();
    mcp_api->tool_register(&(cog_mcp_tool_desc){.name = "game_tool", .description = "", .call = never_call});
    core_api->set_log_level(COG_LOG_ERROR);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, step_with_mcp, nullptr));
}

TEST(on_the_web_registering_mcp_and_a_tool_logs_one_line_and_does_nothing) {
    struct test_child child;
    SPAWN(registers_mcp_on_the_web, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "mcp: a web page cannot listen"));
    CHECK_EQ_PTR(child.output + strlen(child.output) - 1, strchr(child.output, '\n'));
}

#endif
