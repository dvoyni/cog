// The game MCP's tests call: core, headless platform and MCP, run in a child of the test's by cog_test_run.

#pragma once

#include "allocations.h"
#include "client.h"

static uint16_t port; // the child's
static double now;    // core's time, in a child that has get_time_now give it

static inline double get_time_now(void) {
    return now;
}

// Defines a TEST named name whose body runs in a child, in cog_test_run, with MCP listening on a free port of a game of
// core and headless platform alone, whose log may say nothing but that.
#define TEST_WITH_MCP(name) TEST_WITH_TOOLS(name, register_no_tools)

// The same, with the tools that register_tools registers.
#define TEST_WITH_TOOLS(name, register_tools)                                                                          \
    static void name##_body(void);                                                                                     \
    static int name##_run(void *) {                                                                                    \
        if (platform_api->test_step()) name##_body();                                                                  \
        return 0;                                                                                                      \
    }                                                                                                                  \
    TEST_CHILD(name##_child) {                                                                                         \
        port = find_free_port();                                                                                       \
        compose_with_mcp();                                                                                            \
        register_tools();                                                                                              \
        CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, name##_run, nullptr));                                        \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_child, &child);                                                                                   \
        CHECK_EQ_STR("", child.output);                                                                                \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    }                                                                                                                  \
    static void name##_body(void)

// Has a broken pipe end the child, as it ends a game, whatever the runner left.
static inline void reset_pipe_signal(void) {
#if !defined(_WIN32)
    signal(SIGPIPE, SIG_DFL);
#endif
}

static void compose_with_mcp(void) {
    reset_pipe_signal();
    cog_core_builtin_register();
    cog_platform_headless_register();
    cog_api_register(COG_CORE_API, test_allocations_core, nullptr);
    cog_mcp_builtin_register(port, "the tests' game", "It has no rules.");
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
}

static inline void register_no_tools(void) {}
