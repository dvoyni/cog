// What a quit and a suspend do to requests in flight, through the api alone, on every system but the web, told by what
// the tests' server, server.js, received (architecture.md, Quitting and suspending and Testing). The game quits in a
// child, and another child then asks the server what came of its requests.

#include "server.h"

// The requests here fail by no timeout of their own, so one waited for by mistake is waited for in vain.
constexpr float long_timeout = 1e6f;

// Ends the test on the web, where a page cannot wait for a request.
#if defined(__wasm__)
#define SKIP_WHERE_NOTHING_WAITS() SKIP("a page cannot wait for a request as it quits or is hidden")
#else
#define SKIP_WHERE_NOTHING_WAITS() ((void)0)
#endif

static cog_request send_to_server(const char *path, float linger) {
    return network_api->request_send(&(cog_request_desc){
        .url = format_server_url("http", path), .timeout = long_timeout, .linger = linger});
}

// ---- a quit

// Larger than the buffers between a client and the server hold, so its end is still to be sent as the game quits.
static unsigned char large_body[16 * 1024 * 1024];

static cog_request lingering_request, dropped_request;

// Another plugin's shutdown, which runs before network's: the loop has ended, and only now may the server take the body
// and answer.
static void release_lingering_request(void *) {
    send_to_server("/release/lingering", long_timeout);
}

static int quit_with_requests_in_flight(void *) {
    lingering_request = network_api->request_send(&(cog_request_desc){.url = format_server_url("http", "/hold/lingering"),
                                                                      .method = "POST",
                                                                      .body = COG_BYTES(large_body),
                                                                      .timeout = long_timeout,
                                                                      .linger = long_timeout});
    dropped_request = send_to_server("/hold/dropped", 0);
    check_text(200, "arrived", get_from_server("/arrived/lingering"));
    check_text(200, "arrived", get_from_server("/arrived/dropped"));
    return 0;
}

TEST_CHILD(quits_with_requests_in_flight) {
    compose_with_server();
    cog_plugin_register_lifetime(&(cog_plugin_lifetime){.shutdown = release_lingering_request}, nullptr);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, quit_with_requests_in_flight, nullptr));
    check_text(200, "received 16777216 bytes", lingering_request);
    CHECK(network_api->request_get_state(dropped_request) != COG_REQUEST_READY);
    CHECK_EQ_INT(0, warnings.count);
}

CHILD_WITH_SERVER(asks_what_a_quit_left) {
    check_text(200, "16777216 bytes", get_from_server("/received/lingering"));
    check_text(200, "answered", get_from_server("/ended/lingering"));
    check_text(200, "cut", get_from_server("/ended/dropped"));
}

TEST(a_quit_waits_for_a_request_with_a_linger_which_arrives_whole_and_drops_one_without) {
    SKIP_WHERE_NOTHING_WAITS();
    RUN_CHILD_WITH_SERVER(quits_with_requests_in_flight);
    RUN_CHILD_WITH_SERVER(asks_what_a_quit_left);
}

constexpr float short_linger = 0.25f;
static double quit_at;

static int quit_with_a_short_linger(void *) {
    send_to_server("/hold/short", short_linger);
    check_text(200, "arrived", get_from_server("/arrived/short"));
    quit_at = core_api->get_time();
    return 0;
}

TEST_CHILD(quits_with_a_short_linger) {
    compose_with_server();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, quit_with_a_short_linger, nullptr));
    CHECK(core_api->get_time() - quit_at >= short_linger);
    CHECK_EQ_INT(0, warnings.count);
}

CHILD_WITH_SERVER(asks_what_a_short_linger_left) {
    check_text(200, "cut", get_from_server("/ended/short"));
}

TEST(a_linger_that_runs_out_ends_the_quits_wait_and_drops_its_request) {
    SKIP_WHERE_NOTHING_WAITS();
    RUN_CHILD_WITH_SERVER(quits_with_a_short_linger);
    RUN_CHILD_WITH_SERVER(asks_what_a_short_linger_left);
}

// ---- a suspend

static cog_request request_sent_at_suspend;

static void send_at_suspend(void *) {
    request_sent_at_suspend = send_to_server("/status/200", long_timeout);
}

CHILD_WITH_SERVER(suspends_with_requests_in_flight) {
    cog_request left_alone = send_to_server("/hold/left-alone", 0);
    cog_request run_out = send_to_server("/hold/run-out", 0.1f);
    check_text(200, "arrived", get_from_server("/arrived/left-alone"));
    check_text(200, "arrived", get_from_server("/arrived/run-out"));
    platform_api->on_app_suspend(send_at_suspend, nullptr);
    platform_api->test_app_suspend();
    platform_api->test_step();
    // Not stepped for here: the suspend itself waited.
    check_text(200, "status 200", request_sent_at_suspend);
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(left_alone));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(run_out));

    platform_api->test_app_resume();
    check_text(200, "released", get_from_server("/release/left-alone"));
    check_text(200, "released", get_from_server("/release/run-out"));
    wait_for_request(left_alone);
    check_text(200, "received 0 bytes", left_alone);
    wait_for_request(run_out);
    check_text(200, "received 0 bytes", run_out);
}

TEST(a_suspend_waits_for_a_request_with_a_linger_and_leaves_the_others_to_be_answered_after_the_resume) {
    SKIP_WHERE_NOTHING_WAITS();
    RUN_CHILD_WITH_SERVER(suspends_with_requests_in_flight);
}
