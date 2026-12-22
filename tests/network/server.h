// How a test talks to the tests' server, tests/network/server.js, on every system (architecture.md, Testing): the
// server's port, which its runner passes it; a test's body, run in a child that steps the engine as it waits, since a
// page's requests move only then; and what cog logged of a request that failed.

#pragma once

#include "cog.h"
#include "run.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

// The server's port, as text, or NULL where the program runs without it.
static inline const char *get_server_port(void) {
    const char *port = getenv("COG_NETWORK_SERVER");
    return port && *port ? port : nullptr;
}

// Why this system runs no test of the server's yet: cog has no client for it. The ticket that writes one takes its
// system out of here.
static inline const char *why_no_client(void) {
#if defined(__linux__) && !defined(__ANDROID__)
    return nullptr;
#else
    return "cog sends nothing on this system yet";
#endif
}

// The same of its WebSockets.
static inline const char *why_no_websockets(void) {
#if defined(__linux__) && !defined(__ANDROID__)
    return nullptr;
#else
    return "cog opens no WebSocket on this system yet";
#endif
}

// Ends the test where there is no server to talk to: skipped, saying so, but failed on GitHub Actions, which has Node.
#define REQUIRE_SERVER() REQUIRE_SERVER_FOR(why_no_client())
#define REQUIRE_SERVER_FOR(why_not)                                                                                    \
    do {                                                                                                               \
        if (why_not) SKIP("%s", why_not);                                                                              \
        if (!get_server_port()) END_WITHOUT("no server to talk to: node, which runs it, was not found on PATH");       \
    } while (0)

// Ends the test for want of why, printf-formatted: skipped, but failed on GitHub Actions, which has it.
#define END_WITHOUT(...)                                                                                               \
    do {                                                                                                               \
        if (!on_github_actions()) SKIP(__VA_ARGS__);                                                                   \
        char why_[256];                                                                                                \
        snprintf(why_, sizeof why_, __VA_ARGS__);                                                                      \
        test_check(false, __FILE__, __LINE__, why_);                                                                   \
        return;                                                                                                        \
    } while (0)

// What a child prints, and nothing else, where the server reaches no GitHub.
static const char no_network[] = "no network: the server reaches no https://api.github.com";

// Defines a TEST named name whose body runs in a child, on builtin network over headless platform, inside
// cog_test_run, with the server there; and one of WebSockets.
#define TEST_WITH_SERVER(name) TEST_WITH_SERVER_FOR(name, why_no_client())
#define TEST_WITH_WEBSOCKETS(name) TEST_WITH_SERVER_FOR(name, why_no_websockets())
#define TEST_WITH_SERVER_FOR(name, why_not)                                                                            \
    static void name##_body(void);                                                                                     \
    static int name##_run(void *) {                                                                                    \
        name##_body();                                                                                                 \
        return 0;                                                                                                      \
    }                                                                                                                  \
    TEST_CHILD(name##_child) {                                                                                         \
        cog_core_builtin_register();                                                                                   \
        cog_platform_headless_register();                                                                              \
        cog_network_builtin_register();                                                                                \
        test_get_apis();                                                                                               \
        core_api->on_log(keep_warning, nullptr);                                                                       \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, name##_run, nullptr));                                        \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        REQUIRE_SERVER_FOR(why_not);                                                                                   \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        if (strcmp(child.output, no_network) == 0) END_WITHOUT("%s", no_network);                                      \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    }                                                                                                                  \
    static void name##_body(void)

// ---- in the child

static struct {
    int count;
    char last[512];
} warnings; // what cog logged at COG_LOG_WARN, from any thread, each before what it is about reads FAILED or CLOSED

// The child's log sink: keeps each warning, and prints an error, which fails the test.
static void keep_warning(void *, cog_log_level level, const char *message) {
    if (level == COG_LOG_WARN) {
        warnings.count++;
        snprintf(warnings.last, sizeof warnings.last, "%s", message);
    }
    if (level > COG_LOG_WARN) printf("%s\n", message);
}

// The url of the server's at path, over scheme, such as "http" or "wss": good until 4 later calls.
static inline const char *format_server_url(const char *scheme, const char *path) {
    static char urls[4][256];
    static int next;
    char *url = urls[next++ % 4];
    snprintf(url, sizeof urls[0], "%s://127.0.0.1:%s%s", scheme, get_server_port(), path);
    return url;
}

// Steps until request has ended, and gives its state.
static inline cog_request_state wait_for_request(cog_request request) {
    while (network_api->request_get_state(request) == COG_REQUEST_PENDING)
        if (!platform_api->test_step()) break;
    return network_api->request_get_state(request);
}

// Sends desc and waits for it.
static inline cog_request send_and_wait(cog_request_desc desc) {
    cog_request request = network_api->request_send(&desc);
    wait_for_request(request);
    return request;
}

// Sends a GET to the server's path and waits for it.
static inline cog_request get_from_server(const char *path) {
    return send_and_wait((cog_request_desc){.url = format_server_url("http", path)});
}

// GitHub's address, where the server reaches it. Where it does not, "", with no_network printed, which skips the test.
static inline const char *find_github(void) {
    static char address[64];
    // As long as the system takes to say that nothing answers.
    cog_request request =
        send_and_wait((cog_request_desc){.url = format_server_url("http", "/github"), .timeout = 600});
    cog_bytes body = network_api->request_get_body(request);
    if (network_api->request_get_status(request) == 200)
        snprintf(address, sizeof address, "%.*s", (int)body.size, (const char *)body.ptr);
    else printf("%s", no_network);
    network_api->request_close(request);
    return address;
}

// Steps until websocket has a message, or none is to come, and gives whether it has.
static inline bool wait_for_message(cog_websocket websocket, cog_websocket_message *out_message) {
    for (;;) {
        // Before the messages, so that a CLOSED one has no more to come.
        bool is_closed = network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CLOSED;
        if (network_api->websocket_receive(websocket, out_message)) return true;
        if (is_closed || !platform_api->test_step()) return false;
    }
}
