// core's tool for an agent, core_metrics, called by the tests' own client: a stretch of frames whose times and counts
// the game sets, by a clock only it moves (architecture.md, Profiling: An agent's tool).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "metrics.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "mcp/builtin/calls.h"
#include "mcp/game.h"

// ---- the game

typedef struct frame_cost {
    double seconds;
    double work, held; // what it adds to game.work, and to game.held, which stands
    double late;       // to game.late, which is first named where it is not 0
} frame_cost;

static const cog_core_api *counting_core; // got once profiling is on: this file's core_api is one got before
static const frame_cost *costs; // the next frame's
static uint32_t cost_count;     // the frames after them cost nothing

static void add_to_metric(const char *name, cog_metric_unit unit, bool stands, double value) {
    counting_core->metric_add(counting_core->metric_get(name, unit, stands), value);
}

static void spend_frame(void *) {
    if (!cost_count) return;
    frame_cost cost = *costs++;
    cost_count--;
    spend_time(cost.seconds);
    add_to_metric("game.work", COG_METRIC_COUNT, false, cost.work);
    add_to_metric("game.held", COG_METRIC_BYTES, true, cost.held);
    if (cost.late) add_to_metric("game.late", COG_METRIC_SECONDS, false, cost.late);
}

static void register_profiled_game(void) {
    cog_core_metrics_register();
    register_spent_clock();
    counting_core = cog_core_api_get();
    cog_core_mcp_register();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.frame = spend_frame}, nullptr); // while paused too
}

// Calls core_metrics, the first of the frames' costs being that of the frame the call comes in, and gives its answer,
// or its failure's text.
static const char *measure(const char *arguments, const frame_cost *frames, uint32_t count, bool *has_failed) {
    static client agent;
    if (!open_client(&agent, port)) return "nothing, since no server listens";
    costs = frames;
    cost_count = count;
    send_call(&agent, "core_metrics", arguments);
    int status = wait_for_answer(&agent);
    if (status != 200) printf("core_metrics of %s: status %d\n", arguments, status);
    close_socket(agent.socket);
    return read_result(&agent, has_failed);
}

static void check_measured(const char *answer, const char *expected) {
    if (!strstr(answer, expected)) printf("no %s in %s\n", expected, answer);
}

// ---- tests

TEST_WITH_TOOLS(an_agent_reads_what_the_next_frames_cost_while_the_game_is_paused, register_profiled_game) {
    platform_api->loop_pause();
    static const frame_cost frames[] = {
        {10, 1000, 8, 0}, // before the stretch
        {1, 10, 2, 0},
        {4, 20, -4, 0}, // the longest
        {2, 60, 0, 3},
        {1, 30, 0, 5},
        {10, 1000, 1000, 1000}, // after it
    };
    bool has_failed;
    const char *answer = measure("\"frames\":4", frames, sizeof frames / sizeof *frames, &has_failed);
    CHECK(!has_failed);
    check_measured(answer, "{\"frames\":4,\"seconds\":8,\"metrics\":[");
    check_measured(answer, "{\"name\":\"cog.frame\",\"unit\":\"seconds\",\"stands\":false,\"mean\":2,\"highest\":4,"
                           "\"in_longest\":4}");
    check_measured(answer, "{\"name\":\"game.work\",\"unit\":\"count\",\"stands\":false,\"mean\":30,\"highest\":60,"
                           "\"in_longest\":20}");
    check_measured(answer, "{\"name\":\"game.held\",\"unit\":\"bytes\",\"stands\":true,\"mean\":7,\"highest\":10,"
                           "\"in_longest\":6}");
    check_measured(answer, "{\"name\":\"game.late\",\"unit\":\"seconds\",\"stands\":false,\"frames\":2,\"mean\":4,"
                           "\"highest\":5}");
}

TEST_WITH_TOOLS(a_stretch_is_120_frames_or_25_seconds_of_them, register_profiled_game) {
    bool has_failed;
    check_measured(measure("", nullptr, 0, &has_failed), "{\"frames\":120,\"seconds\":0,");
    static const frame_cost slow[] = {{0, 0, 0, 0}, {13, 0, 0, 0}, {13, 0, 0, 0}, {13, 0, 0, 0}};
    check_measured(measure("", slow, sizeof slow / sizeof *slow, &has_failed), "{\"frames\":2,\"seconds\":26,");
    check_measured(measure("\"frames\":0", nullptr, 0, &has_failed), "frames must be a whole number from 1");
    CHECK(has_failed);
    check_measured(measure("\"frames\":1.5", nullptr, 0, &has_failed), "frames must be a whole number from 1");
    CHECK(has_failed);
}

TEST_WITH_TOOLS(a_stretch_given_up_leaves_the_next_one_its_own_frames, register_profiled_game) {
    static const frame_cost left[] = {{0, 0, 0, 0}, {1, 500, 0, 0}, {1, 500, 0, 0}};
    client leaving;
    CHECK(open_client(&leaving, port));
    costs = left;
    cost_count = sizeof left / sizeof *left;
    send_call(&leaving, "core_metrics", "");
    while (cost_count) CHECK(platform_api->test_step());
    close_socket(leaving.socket);
    CHECK(platform_api->test_step());

    static const frame_cost frames[] = {{0, 0, 0, 0}, {1, 1, 0, 0}, {1, 3, 0, 0}};
    bool has_failed;
    const char *answer = measure("\"frames\":2", frames, sizeof frames / sizeof *frames, &has_failed);
    check_measured(answer, "{\"frames\":2,\"seconds\":2,");
    check_measured(answer, "{\"name\":\"game.work\",\"unit\":\"count\",\"stands\":false,\"mean\":2,\"highest\":3,");
}

TEST_WITH_TOOLS(with_profiling_off_core_metrics_names_the_call_that_turns_it_on, cog_core_mcp_register) {
    bool has_failed;
    check_measured(measure("", nullptr, 0, &has_failed), "cog_core_metrics_register()");
    CHECK(has_failed);
}

#endif
