// What a WebSocket has of the browser's alone, on the tests' server, server.js (architecture.md, WebSockets and
// Testing).

#include "server.h"

#if defined(__wasm__)

static cog_websocket open_at(const char *path) {
    return network_api->websocket_open(&(cog_websocket_desc){.url = format_server_url("ws", path)});
}

static void wait_until_open(cog_websocket websocket) {
    while (network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CONNECTING)
        if (!platform_api->test_step()) break;
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
}

TEST_WITH_WEBSOCKETS(on_the_web_the_bytes_unsent_are_the_browsers_own_count) {
    static const unsigned char bytes[1024 * 1024];
    test_web_run_script("window.WebSocket = class extends WebSocket {"
                        "  constructor(url) { super(url); window.opened = this; }"
                        "};");
    cog_websocket websocket = open_at("/websocket/hold/browsers-count");
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"early", 5}, true));
    CHECK_EQ_UINT(5, network_api->websocket_get_unsent(websocket));
    wait_until_open(websocket);
    size_t left = network_api->websocket_get_unsent(websocket);
    CHECK_EQ_INT(test_web_run_script("return opened.bufferedAmount"), (int)left);
    // The browser sends nothing until it has control again.
    for (int i = 0; i < 8; i++) CHECK(network_api->websocket_send(websocket, COG_BYTES(bytes), false));
    CHECK_EQ_UINT(left + 8 * sizeof bytes, network_api->websocket_get_unsent(websocket));
    CHECK_EQ_INT((int)(left + 8 * sizeof bytes), test_web_run_script("return opened.bufferedAmount"));
    check_text(200, "released", get_from_server("/release/browsers-count"));
    network_api->websocket_close(websocket);
}

TEST_WITH_WEBSOCKETS(on_the_web_text_keeps_the_byte_order_mark_it_begins_with) {
    static const char text[] = "\xef\xbb\xbfmarked";
    cog_websocket websocket = open_at("/websocket/echo");
    // Handed to the browser as it opens, and once it is OPEN.
    for (int i = 0; i < 2; i++) {
        CHECK(network_api->websocket_send(websocket, (cog_bytes){text, strlen(text)}, true));
        cog_websocket_message message;
        CHECK(wait_for_message(websocket, &message));
        CHECK_EQ_UINT(strlen(text), message.data.size);
        CHECK(memcmp(text, message.data.ptr, message.data.size) == 0);
    }
    network_api->websocket_close(websocket);
}

// Past what a signed number holds, as a size_t comes to cog.js.
TEST_WITH_WEBSOCKETS(on_the_web_a_message_is_whole_under_the_largest_max_unread) {
    cog_websocket websocket = network_api->websocket_open(
        &(cog_websocket_desc){.url = format_server_url("ws", "/websocket/echo"), .max_unread = SIZE_MAX});
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"whole", 5}, true));
    cog_websocket_message message;
    CHECK(wait_for_message(websocket, &message));
    CHECK_EQ_UINT(5, message.data.size);
    CHECK(memcmp("whole", message.data.ptr, message.data.size) == 0);
    network_api->websocket_close(websocket);
}

// An address cog's checks take and the browser's do not, whose error names it.
TEST_WITH_WEBSOCKETS(on_the_web_an_address_the_browser_refuses_gives_1006_logged_without_its_query) {
    cog_websocket websocket =
        network_api->websocket_open(&(cog_websocket_desc){.url = "ws://256.0.0.1/play?token=secret"});
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(websocket));
    CHECK_EQ_INT(1, warnings.count);
    CHECK(strstr(warnings.last, "network: WebSocket ws://256.0.0.1/play closed with 1006: "));
    CHECK(!strstr(warnings.last, "secret"));
    network_api->websocket_close(websocket);
}

// A game may send on a WebSocket and close it from its log's callback, as the line that says why it ended is logged.
static cog_websocket closed_as_it_ends;

static void close_websocket(void *, cog_log_level level, const char *) {
    if (level < COG_LOG_WARN) return;
    network_api->websocket_send(closed_as_it_ends, (cog_bytes){"too late", 8}, true);
    network_api->websocket_close(closed_as_it_ends);
    closed_as_it_ends = (cog_websocket){};
}

TEST_WITH_WEBSOCKETS(on_the_web_a_websocket_closed_as_its_end_is_logged_ends_once) {
    core_api->on_log(close_websocket, nullptr);
    closed_as_it_ends = open_at("/websocket/close/4001/banned");
    while (closed_as_it_ends.id) platform_api->test_step();
    check_text(200, "status 200", get_from_server("/status/200"));
}

#endif
