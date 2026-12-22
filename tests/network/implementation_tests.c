// network through its api alone, on each implementation in turn, to check that they agree: what a send refuses, on
// every system alike, and what a stale handle and handle 0 give (api.md, network; architecture.md, Requests and
// Headless network). Nothing here is sent. Each runs in a child, whose output is compared.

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
