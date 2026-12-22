// What a quit and a suspend do to requests in flight and to WebSockets, through the api alone, told by what the tests'
// server, server.js, received (architecture.md, Quitting and suspending and Testing). The game quits in a child, and
// another child then asks the server what came of them. A page waits for nothing, so the web has tests of its own for
// requests.

#include "server.h"

// The requests here fail by no timeout of their own, so one waited for by mistake is waited for in vain.
constexpr float long_timeout = 1e6f;

static cog_request send_to_server(const char *path, float linger) {
    return network_api->request_send(&(cog_request_desc){
        .url = format_server_url("http", path), .timeout = long_timeout, .linger = linger});
}

// ---- WebSockets

#if defined(__wasm__)
static const char closed_by_quit[] = "text one\ntext two\nclose 1000"; // a page may send no 1001
#else
static const char closed_by_quit[] = "text one\ntext two\nclose 1001";
#endif

static cog_websocket open_at(const char *path) {
    return network_api->websocket_open(&(cog_websocket_desc){.url = format_server_url("ws", path)});
}

// Sends two messages once websocket is OPEN.
static void send_two(cog_websocket websocket) {
    while (network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CONNECTING)
        if (!platform_api->test_step()) break;
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"one", 3}, true));
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"two", 3}, true));
}

static int quit_with_websockets(void *) {
    send_two(open_at("/websocket/note/quit"));
    cog_websocket closed_before = open_at("/websocket/note/closed-before");
    send_two(closed_before);
    network_api->websocket_close(closed_before);
    return 0;
}

TEST_CHILD(quits_with_websockets) {
    compose_with_server();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, quit_with_websockets, nullptr));
    CHECK_EQ_INT(0, warnings.count);
}

CHILD_WITH_SERVER(asks_what_a_quit_told) {
    check_text(200, closed_by_quit, get_from_server("/messages/quit"));
    check_text(200, "text one\ntext two\nclose 1000", get_from_server("/messages/closed-before"));
}

TEST(a_quit_lets_what_websockets_sent_go_out_and_says_goodbye) {
    if (why_no_websockets()) SKIP("%s", why_no_websockets());
    RUN_CHILD_WITH_SERVER(quits_with_websockets);
    RUN_CHILD_WITH_SERVER(asks_what_a_quit_told);
}

TEST_WITH_WEBSOCKETS(a_suspend_leaves_a_websocket_alone_and_what_came_meanwhile_is_read_after_the_resume) {
    cog_websocket websocket = open_at("/websocket/echo-released/suspend");
    send_two(websocket);
    platform_api->test_app_suspend();
    platform_api->test_step();
    // The server has sent both messages back by its answer.
    check_text(200, "released", get_from_server("/release/suspend"));
    check_text(200, "sent", get_from_server("/sent/suspend"));
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    platform_api->test_app_resume();
    cog_websocket_message message;
    for (int i = 0; i < 2; i++) {
        CHECK(wait_for_message(websocket, &message));
        CHECK(message.data.size == 3 && memcmp(message.data.ptr, i ? "two" : "one", 3) == 0);
    }
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    network_api->websocket_close(websocket);
    CHECK_EQ_INT(0, warnings.count);
}

#if !defined(__wasm__)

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
    RUN_CHILD_WITH_SERVER(suspends_with_requests_in_flight);
}

#else

// ---- a quit on the web, whose page then goes, a child's as the child ends

// Two of these are more than a browser lets outlive a page.
static unsigned char body[40 * 1024];

static cog_request kept_request, uncovered_request, dropped_request;

static cog_request send_body_with_a_linger(const char *path) {
    return network_api->request_send(&(cog_request_desc){.url = format_server_url("http", path), .method = "POST",
                                                         .body = COG_BYTES(body), .timeout = long_timeout,
                                                         .linger = long_timeout});
}

static int quit_with_requests_in_flight(void *) {
    kept_request = send_body_with_a_linger("/hold/kept");
    uncovered_request = send_body_with_a_linger("/hold/uncovered");
    dropped_request = send_to_server("/hold/dropped", 0);
    check_text(200, "arrived", get_from_server("/arrived/kept"));
    check_text(200, "arrived", get_from_server("/arrived/uncovered"));
    check_text(200, "arrived", get_from_server("/arrived/dropped"));
    return 0;
}

TEST_CHILD(quits_with_requests_in_flight) {
    compose_with_server();
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, quit_with_requests_in_flight, nullptr));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(kept_request));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(uncovered_request));
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(dropped_request));
    CHECK_EQ_INT(0, warnings.count);
}

CHILD_WITH_SERVER(asks_what_the_page_left) {
    check_text(200, "cut", get_from_server("/ended/dropped"));
    check_text(200, "cut", get_from_server("/ended/uncovered"));
    check_text(200, "released", get_from_server("/release/kept"));
    check_text(200, "40960 bytes", get_from_server("/received/kept"));
    check_text(200, "answered", get_from_server("/ended/kept"));
}

TEST(on_the_web_a_request_with_a_linger_outlives_the_page_within_64_kib_and_a_quit_drops_one_without) {
    RUN_CHILD_WITH_SERVER(quits_with_requests_in_flight);
    RUN_CHILD_WITH_SERVER(asks_what_the_page_left);
}

// ---- a suspend on the web

CHILD_WITH_SERVER(suspends_with_requests_in_flight) {
    cog_request lingering = send_to_server("/hold/lingering", long_timeout);
    cog_request left_alone = send_to_server("/hold/left-alone", 0);
    platform_api->test_app_suspend();
    platform_api->test_step();
    platform_api->test_app_resume();
    check_text(200, "arrived", get_from_server("/arrived/lingering"));
    check_text(200, "arrived", get_from_server("/arrived/left-alone"));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(lingering));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(left_alone));
    check_text(200, "released", get_from_server("/release/lingering"));
    check_text(200, "released", get_from_server("/release/left-alone"));
    wait_for_request(lingering);
    check_text(200, "received 0 bytes", lingering);
    wait_for_request(left_alone);
    check_text(200, "received 0 bytes", left_alone);
}

TEST(on_the_web_a_suspend_waits_for_no_request_and_drops_none) {
    RUN_CHILD_WITH_SERVER(suspends_with_requests_in_flight);
}

#endif
