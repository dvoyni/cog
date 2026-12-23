// The harness's own tests: each runs a fixture test apart from itself and
// checks its outcome and what it printed.

#include "test.h"

#include "cog.h"

#include <math.h>
#include <string.h>

static char message[1024];
static int line; // the line of a fixture's check
static bool ran_past; // whether a fixture went on after its check

static enum test_outcome run(void (*fn)(void)) {
    struct test fixture = {"fixture", fn, nullptr};
    ran_past = false;
    return test_run_one(&fixture, message, sizeof message);
}

// Whether the message starts with "<this file>:<line>: <check>".
static bool says_where(const char *check) {
    char expected[512];
    snprintf(expected, sizeof expected, "%s:%d: %s", __FILE__, line, check);
    return strncmp(message, expected, strlen(expected)) == 0;
}

static void check_true(void) {
    CHECK(1 + 1 == 2);
    ran_past = true;
}

TEST(check_passes_when_its_condition_holds) {
    CHECK_EQ_INT(TEST_PASSED, run(check_true));
    CHECK(ran_past);
    CHECK_EQ_STR("", message);
}

static void check_false(void) {
    line = __LINE__ + 1;
    CHECK(1 + 1 == 3);
    ran_past = true;
}

TEST(check_fails_naming_file_line_and_expression) {
    CHECK_EQ_INT(TEST_FAILED, run(check_false));
    CHECK(says_where("CHECK(1 + 1 == 3) failed\n"));
}

TEST(a_failed_check_ends_its_test) {
    run(check_false);
    CHECK(!ran_past);
}

static void int_equal(void) {
    CHECK_EQ_INT(-7, -3 - 4);
    ran_past = true;
}

static void int_unequal(void) {
    line = __LINE__ + 1;
    CHECK_EQ_INT(-7, 2 + 3);
}

TEST(int_equality_prints_both_values) {
    CHECK_EQ_INT(TEST_PASSED, run(int_equal));
    CHECK(ran_past);
    CHECK_EQ_INT(TEST_FAILED, run(int_unequal));
    CHECK(says_where("CHECK_EQ_INT(-7, 2 + 3) failed\n  expected: -7\n  actual:   5\n"));
}

static void uint_equal(void) {
    CHECK_EQ_UINT(UINT64_MAX, UINT64_MAX);
    ran_past = true;
}

static void uint_unequal(void) {
    line = __LINE__ + 1;
    CHECK_EQ_UINT(UINT64_MAX, 1u);
}

TEST(uint_equality_prints_both_values) {
    CHECK_EQ_INT(TEST_PASSED, run(uint_equal));
    CHECK(ran_past);
    CHECK_EQ_INT(TEST_FAILED, run(uint_unequal));
    CHECK(says_where("CHECK_EQ_UINT(UINT64_MAX, 1u) failed\n"
                     "  expected: 18446744073709551615\n  actual:   1\n"));
}

static void float_within(void) {
    CHECK_EQ_FLOAT(1.0, 1.0009, 0.001);
    CHECK_EQ_FLOAT(1.0, 0.9991, 0.001);
    CHECK_EQ_FLOAT(0.1 + 0.2, 0.3, 1e-9);
    CHECK_EQ_FLOAT(INFINITY, INFINITY, 0.0);
    ran_past = true;
}

static void float_outside(void) {
    line = __LINE__ + 1;
    CHECK_EQ_FLOAT(1.0, 1.25, 0.001);
}

static void float_below(void) {
    CHECK_EQ_FLOAT(1.0, 0.75, 0.001);
}

static void float_nan(void) {
    CHECK_EQ_FLOAT(NAN, NAN, INFINITY);
}

TEST(float_equality_passes_within_its_tolerance) {
    CHECK_EQ_INT(TEST_PASSED, run(float_within));
    CHECK(ran_past);
}

TEST(float_equality_fails_outside_its_tolerance_printing_both_values) {
    CHECK_EQ_INT(TEST_FAILED, run(float_outside));
    CHECK(says_where("CHECK_EQ_FLOAT(1.0, 1.25) failed\n"
                     "  expected: 1 (within 0.001)\n  actual:   1.25\n"));
    CHECK_EQ_INT(TEST_FAILED, run(float_below));
    CHECK_EQ_INT(TEST_FAILED, run(float_nan));
}

static void str_equal(void) {
    char built[] = {'c', 'o', 'g', '\0'};
    CHECK_EQ_STR("cog", built);
    CHECK_EQ_STR(nullptr, nullptr);
    ran_past = true;
}

static void str_unequal(void) {
    line = __LINE__ + 1;
    CHECK_EQ_STR("cog", "dog");
}

static void str_null(void) {
    line = __LINE__ + 1;
    CHECK_EQ_STR("cog", nullptr);
}

TEST(str_equality_prints_both_values) {
    CHECK_EQ_INT(TEST_PASSED, run(str_equal));
    CHECK(ran_past);
    CHECK_EQ_INT(TEST_FAILED, run(str_unequal));
    CHECK(says_where("CHECK_EQ_STR(\"cog\", \"dog\") failed\n"
                     "  expected: \"cog\"\n  actual:   \"dog\"\n"));
    CHECK_EQ_INT(TEST_FAILED, run(str_null));
    CHECK(says_where("CHECK_EQ_STR(\"cog\", nullptr) failed\n"
                     "  expected: \"cog\"\n  actual:   NULL\n"));
}

static int cells[2];

static void ptr_equal(void) {
    CHECK_EQ_PTR(&cells[0], cells);
    ran_past = true;
}

static void ptr_unequal(void) {
    line = __LINE__ + 1;
    CHECK_EQ_PTR(&cells[0], &cells[1]);
}

TEST(ptr_equality_prints_both_values) {
    CHECK_EQ_INT(TEST_PASSED, run(ptr_equal));
    CHECK(ran_past);
    CHECK_EQ_INT(TEST_FAILED, run(ptr_unequal));
    char values[128];
    snprintf(values, sizeof values, "  expected: %p\n  actual:   %p\n", (void *)&cells[0],
             (void *)&cells[1]);
    CHECK(says_where("CHECK_EQ_PTR(&cells[0], &cells[1]) failed\n"));
    CHECK(strstr(message, values));
}

static void skipped(void) {
    SKIP("no %s on this machine", "GPU");
    ran_past = true;
}

TEST(skip_ends_its_test_with_its_reason) {
    CHECK_EQ_INT(TEST_SKIPPED, run(skipped));
    CHECK(!ran_past);
    CHECK_EQ_STR("no GPU on this machine\n", message);
}

static void pass(void) {}

static void fail(void) {
    CHECK(false);
}

static void skip(void) {
    SKIP("lacking");
}

static struct test fixtures[] = {
    {"alpha_passes", pass, &fixtures[1]},
    {"alpha_fails", fail, &fixtures[2]},
    {"beta_skips", skip, &fixtures[3]},
    {"beta_passes", pass, &fixtures[4]},
    {"gamma_passes", pass, nullptr},
};

static bool counted_in(const char *filter, struct test_shard shard, int passed, int failed, int skipped) {
    struct test_counts counts = test_run(fixtures, filter, shard, nullptr);
    return counts.passed == passed && counts.failed == failed && counts.skipped == skipped;
}

static bool counted(const char *filter, int passed, int failed, int skipped) {
    return counted_in(filter, test_whole, passed, failed, skipped);
}

TEST(a_run_counts_passed_failed_and_skipped_apart) {
    CHECK(counted(nullptr, 3, 1, 1));
    CHECK(counted("", 3, 1, 1));
}

TEST(a_filter_runs_the_tests_whose_names_contain_it) {
    CHECK(counted("alpha", 1, 1, 0));
    CHECK(counted("beta", 1, 0, 1));
    CHECK(counted("_passes", 3, 0, 0));
    CHECK(counted("gamma_passes", 1, 0, 0));
    CHECK(counted("delta", 0, 0, 0));
}

TEST(a_shard_runs_every_nth_test_the_filter_picks_from_its_own_index) {
    CHECK(counted_in(nullptr, (struct test_shard){0, 2}, 2, 0, 1));
    CHECK(counted_in(nullptr, (struct test_shard){1, 2}, 1, 1, 0));
    CHECK(counted_in("_passes", (struct test_shard){1, 2}, 1, 0, 0));
    CHECK(counted_in("alpha", (struct test_shard){1, 2}, 0, 1, 0));
    CHECK(counted_in(nullptr, (struct test_shard){4, 5}, 1, 0, 0));
    CHECK(counted_in(nullptr, (struct test_shard){0, 1}, 3, 1, 1));
}

TEST(a_shard_is_read_as_its_index_and_count) {
    struct test_shard shard;
    CHECK(test_shard_parse("2/3", &shard));
    CHECK_EQ_INT(2, shard.index);
    CHECK_EQ_INT(3, shard.count);
    CHECK(!test_shard_parse("", &shard));
    CHECK(!test_shard_parse("3/3", &shard));
    CHECK(!test_shard_parse("0/0", &shard));
    CHECK(!test_shard_parse("-1/2", &shard));
    CHECK(!test_shard_parse("1/2x", &shard));
    CHECK(!test_shard_parse("1", &shard));
}

static void logs_an_error(void) {
    core_api->log(COG_LOG_ERROR, "fs_api->read: \"%s\": no such file", "save.dat");
    ran_past = true;
}

TEST(an_undeclared_error_fails_its_test_naming_it) {
    CHECK_EQ_INT(TEST_FAILED, run(logs_an_error));
    CHECK(ran_past);
    CHECK_EQ_STR("unexpected error: fs_api->read: \"save.dat\": no such file\n", message);
}

static void logs_two_errors(void) {
    core_api->log(COG_LOG_ERROR, "first");
    core_api->log(COG_LOG_ERROR, "second");
}

TEST(undeclared_errors_past_the_first_are_counted) {
    CHECK_EQ_INT(TEST_FAILED, run(logs_two_errors));
    CHECK_EQ_STR("unexpected error: first\n  and 1 more\n", message);
}

static void declares_the_error(void) {
    EXPECT_ERROR("no such file");
    logs_an_error();
}

TEST(a_declared_error_passes) {
    CHECK_EQ_INT(TEST_PASSED, run(declares_the_error));
    CHECK_EQ_STR("", message);
}

static void declares_an_error_that_never_comes(void) {
    line = __LINE__ + 1;
    EXPECT_ERROR("no such file");
}

TEST(a_declared_error_that_never_comes_fails_its_test) {
    CHECK_EQ_INT(TEST_FAILED, run(declares_an_error_that_never_comes));
    CHECK(says_where("EXPECT_ERROR(\"no such file\") failed: no such error was logged\n"));
}

static void declares_another_error(void) {
    EXPECT_ERROR("not a PNG");
    logs_an_error();
}

TEST(an_error_unlike_the_declared_one_fails_its_test) {
    CHECK_EQ_INT(TEST_FAILED, run(declares_another_error));
    CHECK(strstr(message, "unexpected error: fs_api->read: \"save.dat\": no such file\n"));
    CHECK(strstr(message, "EXPECT_ERROR(\"not a PNG\") failed"));
}

static void fails_at_a_call(void) {
    EXPECT_ERROR("core_api->rng_u32: rng is NULL");
    core_api->rng_u32(nullptr);
}

TEST(a_test_hears_the_error_the_test_before_it_logged_within_the_second) {
    CHECK_EQ_INT(TEST_PASSED, run(fails_at_a_call));
    CHECK_EQ_INT(TEST_PASSED, run(fails_at_a_call));
}

static void logs_below_error(void) {
    core_api->log(COG_LOG_WARN, "a warning");
    core_api->log(COG_LOG_INFO, "some news");
}

TEST(messages_below_error_pass) {
    CHECK_EQ_INT(TEST_PASSED, run(logs_below_error));
}

static void swallow(void *, cog_log_level, const char *) {}

static void sets_its_own_sink(void) {
    core_api->on_log(swallow, nullptr);
    core_api->set_log_level(COG_LOG_FATAL);
    logs_an_error();
}

TEST(a_test_that_sets_its_own_sink_and_level_gets_the_harness_back) {
    CHECK_EQ_INT(TEST_PASSED, run(sets_its_own_sink));
    CHECK_EQ_INT(TEST_FAILED, run(logs_an_error));
}

// What the fixtures' end calls heard, in order.
static char ends[16];

static void end_a(void) {
    strcat(ends, "a");
}

static void end_b(void) {
    strcat(ends, "b");
}

static void ends_and_passes(void) {
    test_at_end(end_a);
    test_at_end(end_b);
}

static void ends_and_fails(void) {
    test_at_end(end_a);
    CHECK(false);
}

static void ends_and_skips(void) {
    test_at_end(end_b);
    SKIP("lacking");
}

static void ends_too_often(void) {
    for (int i = 0; i < 5; i++) test_at_end(end_a);
}

TEST(at_end_calls_run_once_the_test_ends_last_set_first_whether_it_passed_failed_or_skipped) {
    ends[0] = 0;
    CHECK_EQ_INT(TEST_PASSED, run(ends_and_passes));
    CHECK_EQ_STR("ba", ends);
    CHECK_EQ_INT(TEST_FAILED, run(ends_and_fails));
    CHECK_EQ_STR("baa", ends);
    CHECK_EQ_INT(TEST_SKIPPED, run(ends_and_skips));
    CHECK_EQ_STR("baab", ends);
}

TEST(a_fifth_at_end_call_in_one_test_fails_it_and_the_four_before_it_run) {
    ends[0] = 0;
    CHECK_EQ_INT(TEST_FAILED, run(ends_too_often));
    CHECK_EQ_STR("test_at_end failed: more than 4 in one test\n", message);
    CHECK_EQ_STR("aaaa", ends);
}

TEST_CHILD(prints_two_lines) {
    cog_plugin_register_builtins();
    test_get_apis();
    printf("one\ntwo\n");
}

TEST(a_childs_lines_end_in_a_newline_on_every_system) {
    struct test_child child;
    SPAWN(prints_two_lines, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("one\ntwo\n", child.output);
}

// Lines shaped as the system writes them: Apple's NSLog and CFLog lines, and Mali's Vulkan driver's, beside the
// child's own, and near misses, which stay.
TEST_CHILD(prints_lines_beside_the_systems) {
    cog_plugin_register_builtins();
    test_get_apis();
    printf("2026-12-13 09:32:32.200 test-harness[10292:28752] TSM AdjustCapsLockLED - Auto\n"
           "ERROR: platform_api->set_cursor: cursor 11 is not a cog_cursor\n"
           "2026-12-13 09:32:32.201 test-harness[10292:a0b] another\n"
           "Could not open module param file '/sys/module/mali_kbase/parameters/large_page_conf'\n"
           "tests/run.h:38: CHECK_EQ_STR(\"\", after_version(child)) failed\n"
           "2026-12-13 09:32:32 test-harness[10292:28752] no milliseconds\n"
           "2026-12-13 09:32:32.202 test-harness: no process id\n"
           "2026-12-13 09:32:32.203 test-harness[10292:28752] at the end, unended");
}

TEST(a_childs_output_drops_the_lines_the_system_wrote_and_keeps_its_own) {
    struct test_child child;
    SPAWN(prints_lines_beside_the_systems, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK_EQ_STR("ERROR: platform_api->set_cursor: cursor 11 is not a cog_cursor\n"
                 "tests/run.h:38: CHECK_EQ_STR(\"\", after_version(child)) failed\n"
                 "2026-12-13 09:32:32 test-harness[10292:28752] no milliseconds\n"
                 "2026-12-13 09:32:32.202 test-harness: no process id\n",
                 child.output);
}

static void update_nothing(void *) {}

// Once an update has shown it the window, reads what each headless implementation alone answers: a window though the
// run asked for none, a device with no name, a request that fails with nothing logged, and no mix to render; and scene,
// a builtin registered beside them.
static int body_reading_headless(void *) {
    float samples[2];
    cog_request request = network_api->request_send(&(cog_request_desc){.url = "https://game.example/"});
    if (!platform_api->test_step()) return 1;
    printf("window %d, device %d \"%s\", request %d, mix %u, scene %d\n", platform_api->is_window_created(),
           gfx_api->has_device(), platform_api->get_platform_info().gpu_name, network_api->request_get_state(request),
           audio_api->test_render(samples, 1), scene_api != nullptr);
    return 0;
}

TEST_CHILD(composes_on_headless) {
    test_register_headless();
    test_get_apis();
    platform_api->on_update(update_nothing, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true}, body_reading_headless, nullptr));
}

TEST(a_child_composed_by_test_register_headless_runs_the_builtins_over_headless_platform_gfx_network_and_audio) {
    struct test_child child;
    SPAWN(composes_on_headless, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "window 1, device 1 \"\", request 2, mix 0, scene 1\n"));
    CHECK(!strstr(child.output, "network:"));
    CHECK(strstr(child.output, "ERROR: audio_api->test_render: headless audio mixes nothing\n"));
}

// In the Simulator, a child the engine ends for want of a GPU adapter skips its test, quoting the engine's line, where
// this process gets no Metal either; with Metal, and elsewhere, the test goes on past the spawn, failing as it would.

TEST_CHILD(finds_no_gpu_adapter) {
    cog_plugin_register_builtins();
    test_get_apis();
    core_api->fail_engine("cog_run: no GPU adapter: forced by a test");
}

static void spawns_a_child_finding_no_gpu_adapter(void) {
    struct test_child child;
    SPAWN(finds_no_gpu_adapter, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

#if TARGET_OS_SIMULATOR
static bool (*metals_answer)(void);

static bool no_metal(void) {
    return false;
}

static bool metal(void) {
    return true;
}

static void give_metals_answer_back(void) {
    test_gets_metal = metals_answer;
}
#endif

TEST(in_the_simulator_a_child_finding_no_gpu_adapter_skips_its_test_where_the_process_gets_no_metal) {
#if TARGET_OS_SIMULATOR
    metals_answer = test_gets_metal;
    test_at_end(give_metals_answer_back);
    test_gets_metal = no_metal;
    CHECK_EQ_INT(TEST_SKIPPED, run(spawns_a_child_finding_no_gpu_adapter));
    CHECK_EQ_STR("SPAWN(finds_no_gpu_adapter): the process spawned in the Simulator gets no Metal: cog_run: no GPU "
                 "adapter: forced by a test\n",
                 message);
    test_gets_metal = metal;
#endif
    CHECK_EQ_INT(TEST_FAILED, run(spawns_a_child_finding_no_gpu_adapter));
}
