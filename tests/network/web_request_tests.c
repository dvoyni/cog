// What the browser alone does to a request, on the tests' server, server.js, whose origin is not the page's: it keeps
// from the page an answer CORS does not allow, and sends and keeps no cookie, and no answer, when it is asked not to
// (architecture.md, Requests, What a game must do and Testing).

#include "server.h"

#if defined(__wasm__)

TEST_WITH_SERVER(on_the_web_an_answer_cors_does_not_allow_reads_failed) {
    cog_request request = get_from_server("/no-cors");
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK_EQ_INT(0, network_api->request_get_status(request));
    CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
    CHECK_EQ_INT(1, warnings.count);
    network_api->request_close(request);

    // The question before a request with a header of the game's own is refused.
    cog_request_header header = {"X-Score", "12"};
    request = send_and_wait((cog_request_desc){
        .url = format_server_url("http", "/no-cors"), .headers = &header, .header_count = 1});
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK_EQ_INT(2, warnings.count);
    network_api->request_close(request);
}

// An address cog's checks take and the browser's do not, whose error names it.
TEST_WITH_SERVER(on_the_web_an_address_the_browser_refuses_is_logged_without_its_query) {
    cog_request request = send_and_wait((cog_request_desc){.url = "http://256.0.0.1/news?token=secret"});
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK_EQ_INT(1, warnings.count);
    CHECK(strstr(warnings.last, "network: GET http://256.0.0.1/news: "));
    CHECK(!strstr(warnings.last, "secret"));
    network_api->request_close(request);
}

// Has window.asked hold the options of the page's last fetch.
static void keep_fetch_options(void) {
    test_web_run_script("const send = window.fetch;"
                        "window.fetch = (url, options) => { window.asked = options; return send(url, options); };");
}

// Each asks for all that a browser lets outlive the page: right after a close it goes without that, since the browser
// has not let go of the closed one yet, and is not refused; some frames later it has it again.
TEST_WITH_SERVER(on_the_web_a_closed_request_with_a_linger_makes_room_for_the_next) {
    static unsigned char body[64 * 1024];
    keep_fetch_options();
    for (int i = 0; i < 5; i++) {
        char path[64];
        snprintf(path, sizeof path, "/hold/closed-%d", i);
        cog_request_desc desc = {
            .url = format_server_url("http", path), .method = "POST", .body = COG_BYTES(body), .linger = 1};
        cog_request closed = network_api->request_send(&desc);
        CHECK(test_web_run_script("return window.asked.keepalive"));
        snprintf(path, sizeof path, "/arrived/closed-%d", i);
        check_text(200, "arrived", get_from_server(path));
        network_api->request_close(closed);
        desc.url = format_server_url("http", "/size");
        check_text(200, "65536 bytes", send_and_wait(desc));
        // The browser itself may go on with a closed one, on one of the few connections it opens to a server.
        snprintf(path, sizeof path, "/release/closed-%d", i);
        check_text(200, "released", get_from_server(path));
    }
}

// The browser would send the cookies of a server that shares the page's origin, which the tests' does not, so what it
// is asked is read instead.
TEST_WITH_SERVER(on_the_web_the_browser_is_asked_for_no_cookies_and_no_cache) {
    keep_fetch_options();
    check_text(200, "status 200", get_from_server("/status/200"));
    CHECK(test_web_run_script("return window.asked.credentials === 'omit' && window.asked.cache === 'no-store'"));
}

// A game may close a request from its log's callback, as the line that says why it failed is logged.
static cog_request closed_as_it_fails;

static void close_request(void *, cog_log_level level, const char *) {
    if (level < COG_LOG_WARN) return;
    network_api->request_close(closed_as_it_fails);
    closed_as_it_fails = (cog_request){};
}

TEST_WITH_SERVER(on_the_web_a_request_closed_as_its_failure_is_logged_ends_once) {
    core_api->on_log(close_request, nullptr);
    closed_as_it_fails = network_api->request_send(&(cog_request_desc){.url = format_server_url("http", "/no-cors")});
    while (closed_as_it_fails.id) platform_api->test_step();
    check_text(200, "status 200", get_from_server("/status/200"));
}

#endif
