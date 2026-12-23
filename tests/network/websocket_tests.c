// WebSockets to the tests' server, server.js, through the api alone, the same on every system (architecture.md,
// WebSockets and Testing; api.md, network). Why one closed differs by system, so a test checks that a reason was logged,
// never its words.

#include "server.h"

static cog_websocket open_at(const char *path) {
    return network_api->websocket_open(&(cog_websocket_desc){.url = format_server_url("ws", path)});
}

static bool send_text(cog_websocket websocket, const char *text) {
    return network_api->websocket_send(websocket, (cog_bytes){text, strlen(text)}, true);
}

// Steps until websocket is no longer in state.
static void wait_while(cog_websocket_state state, cog_websocket websocket) {
    while (network_api->websocket_get_state(websocket) == state)
        if (!platform_api->test_step()) break;
}

static void check_message(const void *bytes, size_t size, bool is_text, cog_websocket websocket) {
    cog_websocket_message message;
    CHECK(wait_for_message(websocket, &message));
    CHECK_EQ_INT(is_text, message.is_text);
    CHECK_EQ_UINT(size, message.data.size);
    CHECK(size == 0 || memcmp(bytes, message.data.ptr, size) == 0);
}

static void check_text_message(const char *text, cog_websocket websocket) {
    check_message(text, strlen(text), true, websocket);
}

// Waits until websocket is CLOSED, with nothing more to read, and checks its code and that why was logged once, with
// its url.
static void check_closed(int code, cog_websocket websocket) {
    cog_websocket_message message;
    CHECK(!wait_for_message(websocket, &message));
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(code, network_api->websocket_get_close_code(websocket));
    CHECK_EQ_INT(1, warnings.count);
    char expected[64];
    snprintf(expected, sizeof expected, " closed with %d", code);
    CHECK(strncmp(warnings.last, "network: WebSocket ws", 21) == 0);
    CHECK(strstr(warnings.last, expected));
    warnings.count = 0;
    network_api->websocket_close(websocket);
}

// What the server says of the WebSocket under name, once it is done.
static void check_server_received(const char *expected, const char *name) {
    char path[64];
    snprintf(path, sizeof path, "/messages/%s", name);
    cog_request request = get_from_server(path);
    cog_bytes body = network_api->request_get_body(request);
    CHECK_EQ_UINT(strlen(expected), body.size);
    CHECK(memcmp(expected, body.ptr, body.size) == 0);
    network_api->request_close(request);
}

// ---- messages

// Around the sizes at which a frame's length takes 2 and 8 bytes more, and larger than any one read or write.
TEST_WITH_SERVER(messages_of_every_size_go_both_ways_as_text_and_as_binary) {
    static const size_t sizes[] = {0, 1, 125, 126, 127, 65535, 65536, 3 * 1024 * 1024};
    constexpr size_t count = sizeof sizes / sizeof *sizes;
    unsigned char *binary = malloc(sizes[count - 1]), *text = malloc(sizes[count - 1]);
    CHECK(binary && text);
    for (size_t i = 0; i < sizes[count - 1]; i++) {
        binary[i] = (unsigned char)(i * 31 + i / 251);
        text[i] = (unsigned char)(' ' + i % 90);
    }
    cog_websocket websocket = open_at("/websocket/echo?token=1");
    // The first while it still connects.
    for (size_t i = 0; i < count; i++) {
        CHECK(network_api->websocket_send(websocket, (cog_bytes){binary, sizes[i]}, false));
        CHECK(network_api->websocket_send(websocket, (cog_bytes){text, sizes[i]}, true));
    }
    for (size_t i = 0; i < count; i++) {
        check_message(binary, sizes[i], false, websocket);
        check_message(text, sizes[i], true, websocket);
    }
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(0, network_api->websocket_get_close_code(websocket));
    // Once it is OPEN, with nothing on its way.
    CHECK(send_text(websocket, "more"));
    check_text_message("more", websocket);
    network_api->websocket_close(websocket);
    CHECK_EQ_INT(0, warnings.count);
    free(binary);
    free(text);
}

TEST_WITH_SERVER(a_message_in_pieces_arrives_whole_and_the_ping_between_them_is_not_told) {
    cog_websocket websocket = open_at("/websocket/pieces");
    check_text_message("four oh four", websocket);
    check_message("\0\1", 2, false, websocket);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    network_api->websocket_close(websocket);
}

TEST_WITH_SERVER(a_servers_ping_is_answered_and_the_game_is_told_nothing) {
    cog_websocket websocket = open_at("/websocket/ping");
    check_text_message("pong are you there", websocket);
    network_api->websocket_close(websocket);
}

TEST_WITH_SERVER(several_websockets_at_once_each_get_their_own_messages) {
    cog_websocket websockets[8];
    char text[16];
    for (int i = 0; i < 8; i++) websockets[i] = open_at("/websocket/echo");
    for (int i = 0; i < 8; i++) {
        snprintf(text, sizeof text, "message %d", i);
        CHECK(send_text(websockets[i], text));
    }
    for (int i = 0; i < 8; i++) {
        snprintf(text, sizeof text, "message %d", i);
        check_text_message(text, websockets[i]);
        network_api->websocket_close(websockets[i]);
    }
}

// ---- the limits

// What the server is told where cog closes a WebSocket itself: a page may send no code but 1000.
#if defined(__wasm__)
constexpr int past_max_unread_code = 1000;
#else
constexpr int past_max_unread_code = 1009;
#endif

static cog_websocket open_with_1000_unread(const char *path) {
    return network_api->websocket_open(
        &(cog_websocket_desc){.url = format_server_url("ws", path), .max_unread = 1000});
}

TEST_WITH_SERVER(past_max_unread_it_closes_with_1006_what_waited_still_to_be_read) {
    static const unsigned char bytes[1001];
    cog_websocket websocket = open_with_1000_unread("/websocket/echo");
    // As much as may wait, twice over, but never at once.
    for (int i = 0; i < 2; i++) {
        CHECK(network_api->websocket_send(websocket, (cog_bytes){bytes, 1000}, false));
        check_message(bytes, 1000, false, websocket);
    }
    CHECK(network_api->websocket_send(websocket, (cog_bytes){bytes, 1001}, false));
    check_closed(1006, websocket);

    websocket = open_with_1000_unread("/websocket/flood/flood");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    wait_while(COG_WEBSOCKET_OPEN, websocket);
    char text[301];
    snprintf(text, sizeof text, "%-300s", "300 bytes, padded with spaces");
    for (int i = 0; i < 3; i++) check_text_message(text, websocket);
    check_closed(1006, websocket);
    char expected[32];
    snprintf(expected, sizeof expected, "close %d", past_max_unread_code);
    check_server_received(expected, "flood");
}

// The server reads nothing until it is released, so what is sent stays here once what is between is full.
TEST_WITH_SERVER(past_16_mb_unsent_a_send_returns_false_until_some_has_gone_out) {
    constexpr size_t limit = 16 * 1024 * 1024, size = 1024 * 1024;
    unsigned char *bytes = calloc(1, size);
    CHECK(bytes);
    cog_websocket websocket = open_at("/websocket/hold/unsent");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    while (network_api->websocket_send(websocket, (cog_bytes){bytes, size}, false)) {}
    CHECK(network_api->websocket_get_unsent(websocket) > 0);
    CHECK(network_api->websocket_get_unsent(websocket) <= limit + size);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(0, warnings.count);

    check_text(200, "released", get_from_server("/release/unsent"));
    while (network_api->websocket_get_unsent(websocket) > 0)
        if (!platform_api->test_step()) break;
    CHECK(send_text(websocket, "more"));
    network_api->websocket_close(websocket);
    free(bytes);
}

// ---- the end

TEST_WITH_SERVER(a_servers_close_gives_its_code_after_the_message_sent_just_before_it) {
    cog_websocket websocket = open_at("/websocket/close/4001/banned");
    check_text_message("the last word", websocket);
    check_closed(4001, websocket);
    websocket = open_at("/websocket/close/1000/");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    wait_while(COG_WEBSOCKET_OPEN, websocket);
    CHECK(!send_text(websocket, "too late"));
    check_text_message("the last word", websocket);
    check_closed(1000, websocket);
    websocket = open_at("/websocket/close/none");
    check_text_message("the last word", websocket);
    check_closed(1005, websocket);
}

TEST_WITH_SERVER(a_drop_gives_1006_after_the_message_sent_just_before_it) {
    cog_websocket websocket = open_at("/websocket/drop");
    check_text_message("the last word", websocket);
    check_closed(1006, websocket);
}

TEST_WITH_SERVER(one_that_never_opens_gives_1006) {
    check_closed(1006, open_at("/forbidden"));
    check_closed(1006, network_api->websocket_open(&(cog_websocket_desc){.url = "ws://127.0.0.1:1/"}));
    check_closed(1006, network_api->websocket_open(&(cog_websocket_desc){.url = "ws://no-such-host.invalid/"}));
    check_closed(1006, network_api->websocket_open(&(cog_websocket_desc){
                           .url = format_server_url("ws", "/hold/websocket"), .timeout = 0.25f}));
    // A certificate no one trusts.
    check_closed(1006, network_api->websocket_open(&(cog_websocket_desc){
                           .url = format_server_url("wss", "/websocket/echo")}));
}

// Apple's client and Chromium close it themselves, for any break of the protocol alike.
#if defined(__APPLE__) || defined(__wasm__)
constexpr int bad_text_code = 1002;
#else
constexpr int bad_text_code = 1007;
#endif

TEST_WITH_SERVER(text_that_is_not_utf_8_closes_it_and_the_server_is_told) {
    cog_websocket websocket = open_at("/websocket/badtext/bad");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    wait_while(COG_WEBSOCKET_OPEN, websocket);
    char expected[32];
    snprintf(expected, sizeof expected, "close %d", bad_text_code);
#if defined(_WIN32)
    // Some versions of WinHTTP refuse it themselves, then send no close: ERROR_WINHTTP_INVALID_SERVER_RESPONSE.
    if (strstr(warnings.last, "(Windows' error 12152)")) snprintf(expected, sizeof expected, "dropped");
#endif
    check_server_received(expected, "bad");
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    network_api->websocket_close(websocket);
}

// ---- a close by the game

TEST_WITH_SERVER(closing_one_lets_what_was_sent_go_out_and_then_closes_with_1000) {
    // While it connects, and once it is open.
    cog_websocket websocket = open_at("/websocket/note/connecting");
    CHECK(send_text(websocket, "one"));
    CHECK(send_text(websocket, "two"));
    network_api->websocket_close(websocket);
    check_server_received("text one\ntext two\nclose 1000", "connecting");

    websocket = open_at("/websocket/note/open");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    CHECK(send_text(websocket, "one"));
    CHECK(send_text(websocket, "two"));
    network_api->websocket_close(websocket);
    check_server_received("text one\ntext two\nclose 1000", "open");
    CHECK_EQ_INT(0, warnings.count);
}

// The server reads nothing until the game has closed it, so most of what was sent is still on its way then.
TEST_WITH_SERVER(closing_one_lets_large_messages_go_out_to_a_server_that_reads_late) {
    constexpr size_t size = 5 * 1024 * 1024;
    unsigned char *bytes = calloc(1, size);
    CHECK(bytes);
    cog_websocket websocket = open_at("/websocket/hold/late-reader");
    wait_while(COG_WEBSOCKET_CONNECTING, websocket);
    for (int i = 0; i < 3; i++) CHECK(network_api->websocket_send(websocket, (cog_bytes){bytes, size}, false));
    network_api->websocket_close(websocket);
    check_text(200, "released", get_from_server("/release/late-reader"));
    check_server_received("binary of 5242880 bytes\nbinary of 5242880 bytes\nbinary of 5242880 bytes\nclose 1000",
                          "late-reader");
    free(bytes);
}
