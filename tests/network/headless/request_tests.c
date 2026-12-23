// Headless network's requests: nothing is sent, and each is PENDING until the next frame and then FAILED, the same each
// run, with nothing logged (architecture.md, Headless network).

#include "cog.h"
#include "run.h"
#include "test.h"

static const cog_request_desc plain = {.url = "https://game.example/"};

static cog_request sent_by_update;

// Sends one in the first update, and says what each update reads of it.
static void send_and_print(void *) {
    if (updates++ == 0) sent_by_update = network_api->request_send(&plain);
    printf("update %d: %d\n", (int)updates, network_api->request_get_state(sent_by_update));
}

static int check_frames(void *) {
    cog_request sent = network_api->request_send(&plain), closed = network_api->request_send(&plain);
    printf("sent: %d\n", network_api->request_get_state(sent));
    network_api->request_close(closed);
    if (!platform_api->test_step()) return 1;
    printf("stepped: %d, status %d, body %zu\n", network_api->request_get_state(sent),
           network_api->request_get_status(sent), network_api->request_get_body(sent).size);
    if (!platform_api->test_step()) return 1;
    network_api->request_close(sent);
    network_api->request_close(sent_by_update);
    return 0;
}

TEST_CHILD(sends_on_headless) {
    test_register_headless();
    test_get_apis();
    // Before the run, as in main() after the composition.
    cog_request early = network_api->request_send(&plain);
    printf("early: %d\n", network_api->request_get_state(early));
    platform_api->on_update(send_and_print, nullptr);
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, check_frames, nullptr));
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(early));
    // Closed, it is stale.
    network_api->request_close(early);
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(early));
}

TEST(a_request_is_pending_until_the_next_frame_and_then_failed_the_same_each_run) {
    for (int run = 0; run < 2; run++) {
        struct test_child child;
        SPAWN(sends_on_headless, &child);
        CHECK_EQ_INT(0, child.exit_code);
        const char *stale = strstr(child.output, "ERROR: ");
        CHECK(stale != nullptr);
        CHECK(strstr(stale, "network_api->request_get_state: request 0x") && strstr(stale, " is stale\n"));
        child.output[stale - child.output] = 0;
        CHECK_EQ_STR("early: 0\n"
                     "sent: 0\n"
                     "update 1: 0\n"
                     "stepped: 2, status 0, body 0\n"
                     "update 2: 2\n",
                     child.output);
    }
}

enum { item_count = 64 };

static cog_request sent_by_items[item_count];

static bool send_in_item(void *, uint32_t index) {
    sent_by_items[index] = network_api->request_send(&plain);
    return true;
}

static bool close_in_item(void *, uint32_t index) {
    network_api->request_close(sent_by_items[index]);
    return true;
}

static void run_items(cog_job_fn fn, uint32_t count) {
    cog_job job = core_api->job_run(fn, nullptr, count, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

static int count_in_state(cog_request_state state) {
    int count = 0;
    for (int i = 0; i < item_count; i++) count += network_api->request_get_state(sent_by_items[i]) == state;
    return count;
}

// From jobs, sent and then closed, half of them before the frame that fails them and half after.
static int check_jobs(void *) {
    run_items(send_in_item, item_count);
    printf("pending: %d\n", count_in_state(COG_REQUEST_PENDING));
    run_items(close_in_item, item_count / 2);
    if (!platform_api->test_step()) return 1;
    core_api->set_log_level(COG_LOG_FATAL); // the closed ones are stale
    printf("failed: %d\n", count_in_state(COG_REQUEST_FAILED));
    for (int i = 0; i < item_count / 2; i++) sent_by_items[i] = sent_by_items[item_count / 2 + i];
    run_items(close_in_item, item_count / 2);
    return 0;
}

TEST_CHILD(uses_jobs_on_headless) {
    test_register_headless();
    test_get_apis();
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, check_jobs, nullptr));
}

TEST(requests_are_sent_and_closed_from_jobs) {
    struct test_child child;
    SPAWN(uses_jobs_on_headless, &child);
    CHECK_EQ_STR("pending: 64\nfailed: 64\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}
