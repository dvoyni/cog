// Standalone, storefront for a game on no store: what each call answers in main() after the composition, before any
// run, and from jobs while the engine runs; and the last error a NULL or empty name sets. The harness fails a test on
// any error it does not expect.

#include "test.h"

#include "cog.h"

#include <string.h>

// Makes every call as a game does, and gives whether each answered as on no store, with no last error set on this
// thread, which has none yet.
static bool answers_as_on_no_store(void) {
    storefront_api->unlock_achievement("first_blood");
    storefront_api->unlock_achievement("first_blood");
    storefront_api->set_stat("kills", INT32_MIN);
    storefront_api->set_stat("kills", INT32_MAX);
    storefront_api->open_store_page("480");
    storefront_api->open_store_page(nullptr);
    return strcmp(storefront_api->get_player_name(), "") == 0 && !storefront_api->has_store_page() &&
           strcmp(core_api->get_last_error(), "") == 0;
}

TEST_CHILD(calls_before_a_run) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK(answers_as_on_no_store());
}

TEST(before_a_run_it_accepts_everything_and_has_no_player_name_and_no_store_page) {
    struct test_child child;
    SPAWN(calls_before_a_run, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

enum { items = 64 };

static bool answered[items];

static bool call_in_item(void *, uint32_t index) {
    answered[index] = answers_as_on_no_store();
    return true;
}

static int call_from_jobs(void *) {
    cog_job job = core_api->job_run(call_in_item, nullptr, items, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int i = 0; i < items; i++)
        if (!answered[i]) return 1;
    return 0;
}

TEST_CHILD(calls_from_jobs) {
    test_register_headless();
    test_get_apis();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){0}, call_from_jobs, nullptr));
}

TEST(from_jobs_it_answers_the_same) {
    struct test_child child;
    SPAWN(calls_from_jobs, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST(a_null_or_empty_achievement_name_sets_the_last_error) {
    EXPECT_ERROR("storefront_api->unlock_achievement: name is NULL");
    storefront_api->unlock_achievement(nullptr);
    CHECK_EQ_STR("storefront_api->unlock_achievement: name is NULL", core_api->get_last_error());
    EXPECT_ERROR("storefront_api->unlock_achievement: name is empty");
    storefront_api->unlock_achievement("");
    CHECK_EQ_STR("storefront_api->unlock_achievement: name is empty", core_api->get_last_error());
}

TEST(a_null_or_empty_stat_name_sets_the_last_error) {
    EXPECT_ERROR("storefront_api->set_stat: name is NULL");
    storefront_api->set_stat(nullptr, 1);
    CHECK_EQ_STR("storefront_api->set_stat: name is NULL", core_api->get_last_error());
    EXPECT_ERROR("storefront_api->set_stat: name is empty");
    storefront_api->set_stat("", 1);
    CHECK_EQ_STR("storefront_api->set_stat: name is empty", core_api->get_last_error());
}
