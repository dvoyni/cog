// platform's tools for an agent, called by the tests' own client: the game paused, stepped and resumed, by one agent or
// two, on test_step and on cog_run's frames, and registered only where platform is (architecture.md, MCP: cog's tools).

#define _DEFAULT_SOURCE // the sockets', under -std=c23

#include "cog.h"
#include "test.h"

#include <string.h>

#if !defined(__wasm__)

#include "core/builtin/core.h"
#include "mcp/game.h"
#include "platform/builtin/base/base.h"

#define HOST "Host: 127.0.0.1:7654\r\n"

// ---- the game

static uint64_t updates; // run, an atomic, and drawn, both by the game's own callbacks
static uint64_t drawn;
static uint32_t held;    // an atomic: the update of this number does not end until it is 0

static void count_update(void *) {
    uint64_t update = __atomic_add_fetch(&updates, 1, __ATOMIC_SEQ_CST);
    while (update == __atomic_load_n(&held, __ATOMIC_SEQ_CST)) cog_wait(&held, (uint32_t)update);
}

static void draw(void *, cog_gfx_texture) {
    drawn = __atomic_load_n(&updates, __ATOMIC_SEQ_CST);
}

static cog_gfx_texture acquire_fake(void) {
    return (cog_gfx_texture){1};
}

static void present_nothing(void) {}

static void register_game(void) {
    cog_plugin_register_builtin_mcp_tools();
    cog_hooks.acquire = acquire_fake;
    cog_hooks.present = present_nothing;
    platform_api->on_update(count_update, nullptr);
    platform_api->on_render(draw, nullptr);
}

// ---- calls

static void send_call(client *agent, const char *tool, const char *arguments) {
    char body[256];
    int size = snprintf(body, sizeof body,
                        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"%s\","
                        "\"arguments\":{%s}}}",
                        tool, arguments);
    send_post(agent, HOST, body, (size_t)size);
}

// The update an answer describes, checking whether it says the game is paused.
static uint64_t read_update(const client *agent, bool is_paused) {
    char flag[8] = "";
    unsigned long long update = 0;
    const char *text = strstr(agent->body, "\"text\":\"{");
    if (!text || sscanf(text, "\"text\":\"{\\u0022is_paused\\u0022:%7[a-z],\\u0022update\\u0022:%llu}\"", flag,
                        &update) != 2)
        printf("no answer of a tool of time's: %s\n", agent->body);
    if (strcmp(flag, is_paused ? "true" : "false") != 0) printf("is_paused is %s\n", flag);
    return update;
}

static void step_twice(void) {
    CHECK(platform_api->test_step());
    CHECK(platform_api->test_step());
}

// ---- one agent

static const struct {
    const char *tool, *arguments;
    int updates;         // the game runs before the answer, paused as it is called; -1 where it runs on
    const char *failure; // NULL where it is answered
} calls[] = {
    // The first of them finds the game running.
    {"platform_pause", "", -1, nullptr},
    {"platform_step", "\"updates\":1", 1, nullptr},
    {"platform_step", "\"updates\":4", 4, nullptr},
    {"platform_pause", "", 0, nullptr},
    {"platform_step", "", 0, "updates is missing"},
    {"platform_step", "\"updates\":0", 0, "updates must be a whole number from 1 to 4294967295"},
    {"platform_step", "\"updates\":1.5", 0, "updates must be a whole number from 1 to 4294967295"},
    {"platform_step", "\"updates\":4294967296", 0, "updates must be a whole number from 1 to 4294967295"},
    {"platform_resume", "", -1, nullptr},
    {"platform_resume", "", -1, nullptr},
    // And so does this.
    {"platform_step", "\"updates\":3", -1, nullptr},
    {"platform_step", "\"updates\":2", 2, nullptr},
};

TEST_WITH_TOOLS(an_agent_pauses_the_game_steps_it_by_updates_and_resumes_it, register_game) {
    client agent;
    CHECK(open_client(&agent, port));
    for (size_t i = 0; i < sizeof calls / sizeof *calls; i++) {
        uint64_t before = updates;
        double time = platform_api->loop_time();
        send_call(&agent, calls[i].tool, calls[i].arguments);
        CHECK_EQ_INT(200, wait_for_answer(&agent));
        if (calls[i].failure) {
            if (!strstr(agent.body, calls[i].failure) || !strstr(agent.body, "\"isError\":true"))
                printf("%s of %s: %s\n", calls[i].tool, calls[i].arguments, agent.body);
        } else {
            bool resumes = strcmp(calls[i].tool, "platform_resume") == 0;
            uint64_t update = read_update(&agent, !resumes);
            CHECK_EQ_UINT(updates, update);
            CHECK_EQ_UINT(drawn, update);
            uint64_t ran = updates;
            step_twice();
            CHECK_EQ_UINT(ran + (resumes ? 2 : 0), updates);
        }
        if (calls[i].updates < 0) continue;
        CHECK_EQ_UINT(before + (uint64_t)calls[i].updates, updates);
        CHECK_EQ_FLOAT(time + calls[i].updates / 60.0, platform_api->loop_time(), 1e-9);
    }
    // With no update callback there is none to run.
    platform_api->on_update(nullptr, nullptr);
    send_call(&agent, "platform_step", "\"updates\":5");
    CHECK_EQ_INT(200, wait_for_answer(&agent));
    CHECK_EQ_UINT(updates, read_update(&agent, true));
}

// ---- cog_run's frames

// Steps by two updates, the second longer than three frames where a worker runs it: no answer comes until it has ended
// and been drawn, and then in the frame that draws it.
TEST_CHILD(steps_across_frames) {
    port = find_free_port();
    compose_with_mcp();
    register_game();
    test_allocations_api.get_time = get_time_now;
    cog_hooks.clock = get_time_now;
    cog_loop_start();
    client agent;
    cog_loop_frame();
    cog_loop_wait_for_update();
    CHECK(open_client(&agent, port));
    platform_api->loop_pause();
    uint64_t last = updates + 2;
    if (core_api->job_get_worker_count() > 0) __atomic_store_n(&held, (uint32_t)last, __ATOMIC_SEQ_CST);
    send_call(&agent, "platform_step", "\"updates\":2");
    while (__atomic_load_n(&updates, __ATOMIC_SEQ_CST) < last) {
        now += 1.0 / 60;
        cog_loop_frame();
        receive_some(&agent);
        CHECK_EQ_UINT(0, agent.received_size);
    }
    for (int frame = 0; frame < 3 && held; frame++) {
        cog_loop_frame();
        receive_some(&agent);
        CHECK_EQ_UINT(0, agent.received_size);
    }
    CHECK_EQ_UINT(last - 1, drawn);
    __atomic_store_n(&held, 0, __ATOMIC_SEQ_CST);
    cog_wake_all(&held);
    cog_loop_wait_for_update();
    cog_loop_frame();
    CHECK_EQ_UINT(last, drawn);
    int status;
    do receive_some(&agent);
    while (!(status = take_answer(&agent)) && !agent.is_ended);
    CHECK_EQ_INT(200, status);
    CHECK_EQ_UINT(last, read_update(&agent, true));
    CHECK_EQ_UINT(last, updates);
}

TEST(a_step_answers_in_the_frame_that_draws_its_last_update_even_one_longer_than_a_frame) {
    struct test_child child;
    SPAWN(steps_across_frames, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- two agents

// Sends a call for so many updates, and runs the game until the step has begun: what is left has grown.
static void begin_step(client *agent, uint32_t count) {
    char arguments[32];
    snprintf(arguments, sizeof arguments, "\"updates\":%u", count);
    CHECK(open_client(agent, port));
    send_call(agent, "platform_step", arguments);
    uint32_t left;
    do left = platform_api->loop_get_steps_left();
    while (platform_api->test_step() && platform_api->loop_get_steps_left() <= left);
}

// Pauses the game, so that the updates are counted from the first step.
static void pause_game(void) {
    platform_api->loop_pause();
    step_twice();
}

TEST_WITH_TOOLS(two_agents_steps_run_one_after_the_other_and_a_resume_ends_both, register_game) {
    pause_game();
    uint64_t start = updates;
    client first, second, third;
    begin_step(&first, 20);
    begin_step(&second, 5);
    CHECK_EQ_INT(200, wait_for_answer(&first));
    CHECK_EQ_UINT(start + 20, read_update(&first, true));
    CHECK_EQ_UINT(start + 20, updates);
    CHECK_EQ_INT(200, wait_for_answer(&second));
    CHECK_EQ_UINT(start + 25, read_update(&second, true));
    step_twice();
    CHECK_EQ_UINT(start + 25, updates);

    begin_step(&first, 1000);
    begin_step(&second, 1000);
    CHECK(open_client(&third, port));
    send_call(&third, "platform_resume", "");
    CHECK_EQ_INT(200, wait_for_answer(&third));
    read_update(&third, false);
    CHECK_EQ_INT(200, wait_for_answer(&first));
    CHECK(read_update(&first, false) < start + 1025);
    CHECK_EQ_INT(200, wait_for_answer(&second));
    read_update(&second, false);
}

// Whichever of two steps is given up, the other runs its own updates and no more, and the game is paused after it.
TEST_WITH_TOOLS(a_step_given_up_runs_no_further_and_leaves_the_other_s_updates_to_run, register_game) {
    pause_game();
    client first, second;
    for (int leaving = 0; leaving < 2; leaving++) {
        uint64_t start = updates;
        begin_step(&first, leaving == 0 ? 1000 : 20);
        begin_step(&second, leaving == 0 ? 20 : 1000);
        close_socket(leaving == 0 ? first.socket : second.socket);
        // Until more is off what is left than the one update a frame runs, or none is left.
        uint32_t left;
        do {
            left = platform_api->loop_get_steps_left();
            CHECK(platform_api->test_step());
        } while (left && platform_api->loop_get_steps_left() + 1 >= left);
        client *staying = leaving == 0 ? &second : &first;
        uint64_t ran = updates;
        CHECK_EQ_INT(200, wait_for_answer(staying));
        uint64_t update = read_update(staying, true);
        // The first to come stops where it was asked to; the second still has all of its own to run.
        CHECK_EQ_UINT(leaving == 0 ? ran + 20 : start + 20, update);
        step_twice();
        CHECK_EQ_UINT(update, updates);
        close_socket(staying->socket);
    }
    // One given up with no other leaves the game paused, and the next call works.
    begin_step(&first, 1000);
    close_socket(first.socket);
    while (platform_api->loop_get_steps_left()) CHECK(platform_api->test_step());
    CHECK(platform_api->is_loop_paused());
    uint64_t stopped = updates;
    CHECK(stopped < 1000);
    begin_step(&second, 20);
    CHECK_EQ_INT(200, wait_for_answer(&second));
    CHECK_EQ_UINT(stopped + 20, read_update(&second, true));
}

// ---- which of cog's tools are registered

static void list_tools(void) {
    static const char list[] = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}";
    client agent;
    CHECK(platform_api->test_step() && open_client(&agent, port));
    CHECK_EQ_INT(200, post(&agent, HOST, list, sizeof list - 1));
    CHECK(strstr(agent.body, "\"tools\":[]"));
}

static int run_list_tools(void *) {
    list_tools();
    return 0;
}

// cog's tools registered before platform is, so that it is missing then, while the game still runs to be asked.
TEST_CHILD(registers_tools_with_no_platform) {
    port = find_free_port();
    cog_core_builtin_register();
    cog_mcp_builtin_register(port, "the tests' game", nullptr);
    cog_plugin_register_builtin_mcp_tools();
    cog_platform_headless_register();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, run_list_tools, nullptr));
}

TEST(cog_s_tools_leave_out_those_of_a_module_that_is_not_registered) {
    struct test_child child;
    SPAWN(registers_tools_with_no_platform, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
