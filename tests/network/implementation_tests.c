// network through its api alone, on each implementation in turn, to check that they agree: what a send and
// an open refuse, on every system alike, and what a stale handle and handle 0 give (api.md, network; architecture.md,
// Requests, WebSockets and Headless network). Nothing here is sent. Each runs in a child, whose output is compared.

#include "cog.h"
#include "run.h"
#include "test.h"

// Sends desc, which is refused, and prints the last error, which says why.
static void refuse(cog_request_desc desc) {
    CHECK_EQ_UINT(0, network_api->request_send(&desc).id);
    printf("%s\n", core_api->get_last_error());
}

static void refuse_url(const char *url) {
    refuse((cog_request_desc){.url = url});
}

static void refuse_method(const char *method) {
    refuse((cog_request_desc){.url = "https://game.example/", .method = method});
}

static void refuse_header(const char *name, const char *value) {
    refuse((cog_request_desc){
        .url = "https://game.example/", .headers = &(cog_request_header){name, value}, .header_count = 1});
}

// Runs check in a child on the network register_network registers, over core alone.
static void run_on(void (*register_network)(void), void (*check)(void)) {
    cog_core_builtin_register();
    register_network();
    test_get_apis();
    core_api->set_log_level(COG_LOG_FATAL); // each error is printed by its check
    check();
}

// Defines a TEST named name, which runs check on builtin and on headless and compares what each prints with expected.
#define TEST_ON_BOTH(name, check, expected)                                                                            \
    TEST_CHILD(name##_on_builtin) {                                                                                    \
        run_on(cog_network_builtin_register, check);                                                                   \
    }                                                                                                                  \
    TEST_CHILD(name##_on_headless) {                                                                                   \
        run_on(cog_network_headless_register, check);                                                                  \
    }                                                                                                                  \
    TEST(name) {                                                                                                       \
        struct test_child child;                                                                                       \
        SPAWN(name##_on_builtin, &child);                                                                              \
        CHECK_EQ_STR(expected, child.output);                                                                          \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
        SPAWN(name##_on_headless, &child);                                                                             \
        CHECK_EQ_STR(expected, child.output);                                                                          \
        CHECK_EQ_INT(0, child.exit_code);                                                                              \
    }

#define ERROR "network_api->request_send: "

static void send_bad_urls(void) {
    CHECK_EQ_UINT(0, network_api->request_send(nullptr).id);
    printf("%s\n", core_api->get_last_error());
    refuse_url(nullptr);
    refuse_url("");
    refuse_url("game.example/score?token=secret");
    refuse_url("ftp://game.example/");
    refuse_url("https:/game.example/");
    refuse_url("https://");
    refuse_url("https:///score");
    refuse_url("https://?q");
    refuse_url("https://game example/");
    refuse_url("https://j\xc3\xb6rg.example/");
    refuse_url("https://game.example:0/");
    refuse_url("https://game.example:65536/");
    refuse_url("https://game.example:/");
    refuse_url("https://game.example:80a/");
    refuse_url("https://[::1/");
    refuse_url("https://[]/");
    refuse_url("https://user:secret@game.example/");
    // Nothing of these is shown, since a password may be in them.
    refuse_url("ftp://user:secret@game.example/");
    refuse_url("https://user:sec/ret@game.example/");
    refuse_url("https://game.example/a b");
    refuse_url("https://game.example/\n");
    refuse_url("https://game.example/100%");
    refuse_url("https://game.example/%4g");
    refuse_url("https://game.example/?name=\xc3\xb6");
    refuse_url("https://game.example/#a#b");
}

#define NO_HOST ERROR "desc->url names no host, or no port from 1 to 65535, after its scheme: "
#define NO_SCHEME ERROR "desc->url starts with neither https:// nor http://: "
#define NOT_ENCODED ", which a url holds percent-encoded alone: "

TEST_ON_BOTH(a_bad_url_is_refused, send_bad_urls,
             ERROR "desc is NULL\n"
             ERROR "desc->url is NULL\n"
             NO_SCHEME "\"\"\n"
             NO_SCHEME "\"game.example/score\"\n"
             NO_SCHEME "\"ftp://game.example/\"\n"
             NO_SCHEME "\"https:/game.example/\"\n"
             NO_HOST "\"https://\"\n"
             NO_HOST "\"https:///score\"\n"
             NO_HOST "\"https://\"\n"
             NO_HOST "\"https://game example/\"\n"
             NO_HOST "\"https://j\xc3\xb6rg.example/\"\n"
             NO_HOST "\"https://game.example:0/\"\n"
             NO_HOST "\"https://game.example:65536/\"\n"
             NO_HOST "\"https://game.example:/\"\n"
             NO_HOST "\"https://game.example:80a/\"\n"
             NO_HOST "\"https://[::1/\"\n"
             NO_HOST "\"https://[]/\"\n"
             ERROR "desc->url holds a user's name or password, which a browser refuses\n"
             NO_SCHEME "\"\"\n"
             NO_HOST "\"\"\n"
             ERROR "desc->url has 0x20 at 22" NOT_ENCODED "\"https://game.example/a b\"\n"
             ERROR "desc->url has 0x0a at 21" NOT_ENCODED "\"https://game.example/\n\"\n"
             ERROR "desc->url has 0x25 at 24" NOT_ENCODED "\"https://game.example/100%\"\n"
             ERROR "desc->url has 0x25 at 21" NOT_ENCODED "\"https://game.example/%4g\"\n"
             ERROR "desc->url has 0xc3 at 27" NOT_ENCODED "\"https://game.example/\"\n"
             ERROR "desc->url has 0x23 at 23" NOT_ENCODED "\"https://game.example/\"\n")

static void send_bad_methods_and_bodies(void) {
    refuse_method("");
    refuse_method("GET /");
    refuse_method("CONNECT");
    refuse_method("trace");
    refuse_method("PROPFIND");
    refuse((cog_request_desc){.url = "https://game.example/", .body = {"score", 5}});
    refuse((cog_request_desc){.url = "https://game.example/", .method = "get", .body = {"score", 5}});
    refuse((cog_request_desc){.url = "https://game.example/", .method = "HEAD", .body = {"score", 5}});
    refuse((cog_request_desc){.url = "https://game.example/", .method = "POST", .body = {nullptr, 5}});
}

#define NO_METHOD ERROR "desc->method is none of GET, HEAD, POST, PUT, PATCH, DELETE and OPTIONS, all that every system sends: "

TEST_ON_BOTH(a_bad_method_and_a_get_with_a_body_are_refused, send_bad_methods_and_bodies,
             NO_METHOD "\"\"\n"
             NO_METHOD "\"GET /\"\n"
             NO_METHOD "\"CONNECT\"\n"
             NO_METHOD "\"trace\"\n"
             NO_METHOD "\"PROPFIND\"\n"
             ERROR "desc->body has 5 bytes with a GET, which takes none\n"
             ERROR "desc->body has 5 bytes with a GET, which takes none\n"
             ERROR "desc->body has 5 bytes with a HEAD, which takes none\n"
             ERROR "desc->body is NULL with 5 bytes\n")

static void send_bad_headers(void) {
    refuse((cog_request_desc){.url = "https://game.example/", .header_count = 1});
    refuse_header(nullptr, "1");
    refuse_header("", "1");
    refuse_header("X Score", "1");
    refuse_header("X-Score\r\nHost", "1");
    refuse_header("X-Score", nullptr);
    refuse_header("X-Score", "1\r\nHost: other.example");
    refuse_header("X-Score", "1\n");
    refuse_header("X-Score", "\x7f");
    refuse_header("X-Name", "J\xc3\xb6rg");
    // Named by its place among the others.
    cog_request_header headers[] = {{"Authorization", "Bearer 1"}, {"Host", "other.example"}};
    refuse((cog_request_desc){.url = "https://game.example/", .headers = headers, .header_count = 2});
}

TEST_ON_BOTH(a_bad_header_is_refused, send_bad_headers,
             ERROR "desc->headers is NULL with 1 headers\n"
             ERROR "desc->headers[0] has no header's name: \"\"\n"
             ERROR "desc->headers[0] has no header's name: \"\"\n"
             ERROR "desc->headers[0] has no header's name: \"X Score\"\n"
             ERROR "desc->headers[0] has no header's name: \"X-Score\r\nHost\"\n"
             ERROR "desc->headers[0], X-Score, has a NULL value\n"
             ERROR "desc->headers[0], X-Score, has a line break, 0x0d, in its value\n"
             ERROR "desc->headers[0], X-Score, has a line break, 0x0a, in its value\n"
             ERROR "desc->headers[0], X-Score, has what is not printable ASCII, 0x7f, in its value\n"
             ERROR "desc->headers[0], X-Name, has what is not printable ASCII, 0xc3, in its value\n"
             ERROR "desc->headers[1] is Host, which a browser forbids\n")

static void send_forbidden_headers(void) {
    static const char *const names[] = {"Accept-Charset", "Accept-Encoding", "Access-Control-Request-Headers",
                                        "Access-Control-Request-Method", "Connection", "Content-Length", "Cookie",
                                        "Cookie2", "Date", "DNT", "Expect", "Host", "Keep-Alive", "Origin", "Referer",
                                        "Set-Cookie", "TE", "Trailer", "Transfer-Encoding", "Upgrade", "Via",
                                        "Proxy-Authorization", "Sec-Fetch-Mode", "cOOKIE", "proxy-", "sec-gpc"};
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        CHECK_EQ_UINT(0, network_api->request_send(&(cog_request_desc){.url = "https://game.example/",
                                                                       .headers = &(cog_request_header){names[i], "1"},
                                                                       .header_count = 1}).id);
        char expected[128];
        snprintf(expected, sizeof expected, ERROR "desc->headers[0] is %s, which a browser forbids", names[i]);
        CHECK_EQ_STR(expected, core_api->get_last_error());
    }
    refuse_header("X-HTTP-Method", "TRACE");
    refuse_header("X-HTTP-Method-Override", "PATCH, \tconnect ,PUT");
    refuse_header("x-method-override", "track");
}

TEST_ON_BOTH(each_header_a_browser_forbids_is_refused, send_forbidden_headers,
             ERROR "desc->headers[0] is X-HTTP-Method, which a browser forbids\n"
             ERROR "desc->headers[0] is X-HTTP-Method-Override, which a browser forbids\n"
             ERROR "desc->headers[0] is x-method-override, which a browser forbids\n")

static void send_bad_times(void) {
    refuse((cog_request_desc){.url = "https://game.example/", .timeout = -1});
    refuse((cog_request_desc){.url = "https://game.example/", .timeout = 2000001});
    refuse((cog_request_desc){.url = "https://game.example/", .timeout = __builtin_nanf("")});
    refuse((cog_request_desc){.url = "https://game.example/", .linger = -0.5f});
}

TEST_ON_BOTH(a_time_below_0_or_past_23_days_is_refused, send_bad_times,
             ERROR "desc->timeout is -1 seconds, not from 0 to 2000000\n"
             ERROR "desc->timeout is 2e+06 seconds, not from 0 to 2000000\n"
             ERROR "desc->timeout is nan seconds, not from 0 to 2000000\n"
             ERROR "desc->linger is -0.5 seconds, not from 0 to 2000000\n")

// Handle 0 reads FAILED and sets no last error; a handle never made, which is stale as a closed one is, sets one in
// each call.
static void read_no_request(void) {
    cog_request none = {}, stale = {UINT64_MAX};
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(none));
    CHECK_EQ_INT(0, network_api->request_get_status(none));
    CHECK_EQ_UINT(0, network_api->request_get_body(none).size);
    CHECK_EQ_PTR(nullptr, network_api->request_get_body(none).ptr);
    network_api->request_close(none);
    CHECK_EQ_STR("", core_api->get_last_error());

    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(stale));
    printf("%s\n", core_api->get_last_error());
    CHECK_EQ_INT(0, network_api->request_get_status(stale));
    printf("%s\n", core_api->get_last_error());
    CHECK_EQ_UINT(0, network_api->request_get_body(stale).size);
    printf("%s\n", core_api->get_last_error());
    network_api->request_close(stale);
    printf("%s\n", core_api->get_last_error());
}

TEST_ON_BOTH(request_0_is_ignored_in_silence_and_a_stale_one_reads_failed_and_fails_the_call, read_no_request,
             "network_api->request_get_state: request 0xffffffffffffffff is stale\n"
             "network_api->request_get_status: request 0xffffffffffffffff is stale\n"
             "network_api->request_get_body: request 0xffffffffffffffff is stale\n"
             "network_api->request_close: request 0xffffffffffffffff is stale\n")

// ---- WebSockets

#define OPEN_ERROR "network_api->websocket_open: "
#define SEND_ERROR "network_api->websocket_send: "

static void refuse_websocket(const cog_websocket_desc *desc) {
    CHECK_EQ_UINT(0, network_api->websocket_open(desc).id);
    printf("%s\n", core_api->get_last_error());
}

static void refuse_websocket_url(const char *url) {
    refuse_websocket(&(cog_websocket_desc){.url = url});
}

static void open_bad_websockets(void) {
    refuse_websocket(nullptr);
    refuse_websocket_url(nullptr);
    refuse_websocket_url("game.example/play?token=secret");
    refuse_websocket_url("https://game.example/play");
    refuse_websocket_url("wss://");
    refuse_websocket_url("ws://game.example:0/");
    refuse_websocket_url("wss://user:secret@game.example/");
    refuse_websocket_url("wss://game.example/a b");
    refuse_websocket_url("wss://game.example/play?token=secret#top");
    refuse_websocket(&(cog_websocket_desc){.url = "wss://game.example/", .timeout = -1});
    refuse_websocket(&(cog_websocket_desc){.url = "wss://game.example/", .timeout = 2000001});
}

TEST_ON_BOTH(a_bad_websocket_is_refused, open_bad_websockets,
             OPEN_ERROR "desc is NULL\n"
             OPEN_ERROR "desc->url is NULL\n"
             OPEN_ERROR "desc->url starts with neither wss:// nor ws://: \"game.example/play\"\n"
             OPEN_ERROR "desc->url starts with neither wss:// nor ws://: \"https://game.example/play\"\n"
             OPEN_ERROR "desc->url names no host, or no port from 1 to 65535, after its scheme: \"wss://\"\n"
             OPEN_ERROR "desc->url names no host, or no port from 1 to 65535, after its scheme: \"ws://game.example:0/\"\n"
             OPEN_ERROR "desc->url holds a user's name or password, which a browser refuses\n"
             OPEN_ERROR "desc->url has 0x20 at 20" NOT_ENCODED "\"wss://game.example/a b\"\n"
             OPEN_ERROR "desc->url has a #, which a WebSocket's may not: \"wss://game.example/play\"\n"
             OPEN_ERROR "desc->timeout is -1 seconds, not from 0 to 2000000\n"
             OPEN_ERROR "desc->timeout is 2e+06 seconds, not from 0 to 2000000\n")

// WebSocket 0 reads CLOSED and sets no last error; a stale one sets one in each call.
static void read_no_websocket(void) {
    cog_websocket none = {}, stale = {UINT64_MAX};
    cog_websocket_message message = {{"left", 4}, true};
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(none));
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(none));
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(none));
    CHECK(!network_api->websocket_send(none, (cog_bytes){"hi", 2}, true));
    CHECK(!network_api->websocket_receive(none, &message));
    CHECK_EQ_PTR(nullptr, message.data.ptr);
    CHECK_EQ_UINT(0, message.data.size);
    network_api->websocket_close(none);
    CHECK_EQ_STR("", core_api->get_last_error());

    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(stale));
    printf("%s\n", core_api->get_last_error());
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(stale));
    printf("%s\n", core_api->get_last_error());
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(stale));
    printf("%s\n", core_api->get_last_error());
    CHECK(!network_api->websocket_send(stale, (cog_bytes){"hi", 2}, true));
    printf("%s\n", core_api->get_last_error());
    CHECK(!network_api->websocket_receive(stale, &message));
    printf("%s\n", core_api->get_last_error());
    network_api->websocket_close(stale);
    printf("%s\n", core_api->get_last_error());
}

TEST_ON_BOTH(websocket_0_is_ignored_in_silence_and_a_stale_one_reads_closed_and_fails_the_call, read_no_websocket,
             "network_api->websocket_get_state: websocket 0xffffffffffffffff is stale\n"
             "network_api->websocket_get_close_code: websocket 0xffffffffffffffff is stale\n"
             "network_api->websocket_get_unsent: websocket 0xffffffffffffffff is stale\n"
             "network_api->websocket_send: websocket 0xffffffffffffffff is stale\n"
             "network_api->websocket_receive: websocket 0xffffffffffffffff is stale\n"
             "network_api->websocket_close: websocket 0xffffffffffffffff is stale\n")

static void refuse_text(const char *text) {
    CHECK(!network_api->websocket_send((cog_websocket){}, (cog_bytes){text, strlen(text)}, true));
    printf("%s\n", core_api->get_last_error());
}

// On WebSocket 0, since what a message holds is looked at first.
static void send_bad_messages(void) {
    CHECK(!network_api->websocket_send((cog_websocket){}, (cog_bytes){nullptr, 5}, false));
    printf("%s\n", core_api->get_last_error());
    refuse_text("a\x80");             // a character's later byte with no first
    refuse_text("ab\xc3");            // cut
    refuse_text("\xc3(");             // the second byte is none
    refuse_text("abc\xc1\xbf");       // longer than its character needs, in 2 bytes, 3 and 4
    refuse_text("\xe0\x9f\xbf");
    refuse_text("\xf0\x8f\xbf\xbf");
    refuse_text("abcd\xed\xa0\x80");  // half of a surrogate pair
    refuse_text("\xf4\x90\x80\x80");  // past U+10FFFF
    refuse_text("abcde\xf5\x80\x80\x80");
}

TEST_ON_BOTH(a_message_with_no_bytes_to_read_and_text_that_is_not_utf_8_are_refused, send_bad_messages,
             SEND_ERROR "data is NULL with 5 bytes\n"
             SEND_ERROR "the text is not UTF-8 at 1\n"
             SEND_ERROR "the text is not UTF-8 at 2\n"
             SEND_ERROR "the text is not UTF-8 at 0\n"
             SEND_ERROR "the text is not UTF-8 at 3\n"
             SEND_ERROR "the text is not UTF-8 at 0\n"
             SEND_ERROR "the text is not UTF-8 at 0\n"
             SEND_ERROR "the text is not UTF-8 at 4\n"
             SEND_ERROR "the text is not UTF-8 at 0\n"
             SEND_ERROR "the text is not UTF-8 at 5\n")
