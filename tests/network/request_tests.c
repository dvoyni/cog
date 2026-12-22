// Requests to the tests' server, server.js, and to https://api.github.com, through the api alone, the same on every
// system (architecture.md, Requests and Testing; api.md, network). Why a request failed differs by system, so a test
// checks that a reason was logged, never its words.

#include "server.h"

// That request, which /echo answered, says the server received method for path.
static void check_received(const char *method, const char *path, cog_request request) {
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    char first_line[64];
    int length = snprintf(first_line, sizeof first_line, "%s %s\n", method, path);
    CHECK(strncmp(first_line, read_text(request), (size_t)length) == 0);
}

// ---- answers

TEST_WITH_SERVER(any_answer_is_ready_with_its_status_and_body) {
    check_text(200, "status 200", get_from_server("/status/200"));
    check_text(404, "status 404", get_from_server("/status/404"));
    check_text(500, "status 500", get_from_server("/status/500"));
    check_text(204, "", get_from_server("/empty"));
    CHECK_EQ_INT(0, warnings.count);
}

TEST_WITH_SERVER(a_request_reaches_the_server_with_its_method_headers_and_body) {
    static const char *const methods[] = {"POST", "PUT", "PATCH", "DELETE"};
    unsigned char body[] = {'a', 0, 255, '\n'};
    cog_request_header headers[] = {
        {"Authorization", "Bearer 1"},
        {"Content-Type", "application/x-game"},
        {"X-Score", "12; best"},
        {"X-Empty", ""},
    };
    for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
        cog_request request = send_and_wait((cog_request_desc){.url = format_server_url("http", "/echo?level=3#top"),
                                                               .method = methods[i], .headers = headers,
                                                               .header_count = 4, .body = COG_BYTES(body)});
        check_received(methods[i], "/echo?level=3", request);
        const char *text = read_text(request);
        CHECK(strstr(text, "\nauthorization: Bearer 1\n"));
        CHECK(strstr(text, "\ncontent-type: application/x-game\n"));
        CHECK(strstr(text, "\nx-score: 12; best\n"));
        CHECK(strstr(text, "\nx-empty: \n"));
        CHECK(strstr(text, "\ncontent-length: 4\n"));
        cog_bytes echo = network_api->request_get_body(request);
        CHECK(echo.size > 6 && memcmp((const char *)echo.ptr + echo.size - 6, "\n\na\0\377\n", 6) == 0);
        network_api->request_close(request);
    }
}

TEST_WITH_SERVER(a_request_with_no_body_reaches_the_server) {
    static const char *const methods[] = {"GET", "POST", "PUT", "PATCH", "DELETE", "OPTIONS"};
    for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
        cog_request request =
            send_and_wait((cog_request_desc){.url = format_server_url("http", "/echo"), .method = methods[i]});
        check_received(methods[i], "/echo", request);
        network_api->request_close(request);
    }
    // A HEAD's answer has the headers of a GET's, its length among them, and no body.
    cog_request_desc head = {.url = format_server_url("http", "/bytes/100"), .method = "HEAD"};
    check_text(200, "", send_and_wait(head));
}

// Larger than any one read or write, and than what a client asks the server about first.
TEST_WITH_SERVER(a_large_body_goes_and_comes_back_whole) {
    constexpr size_t size = 3 * 1024 * 1024;
    unsigned char *sent = malloc(size);
    CHECK(sent != nullptr);
    for (size_t i = 0; i < size; i++) sent[i] = (unsigned char)(i * 31 + i / 251);
    cog_request request = send_and_wait((cog_request_desc){
        .url = format_server_url("http", "/echo"), .method = "POST", .body = {sent, size}});
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    CHECK(!strstr(read_text(request), "\nexpect:"));
    cog_bytes echo = network_api->request_get_body(request);
    CHECK(echo.size > size && memcmp((const unsigned char *)echo.ptr + echo.size - size, sent, size) == 0);
    network_api->request_close(request);
    free(sent);
}

TEST_WITH_SERVER(a_compressed_answer_arrives_unpacked) {
    cog_request request = get_from_server("/gzip");
    CHECK_EQ_INT(200, network_api->request_get_status(request));
    CHECK_EQ_UINT(9000, network_api->request_get_body(request).size);
    CHECK(strncmp("unpacked unpacked ", read_text(request), 18) == 0);
    network_api->request_close(request);
}

// Each redirect gives a cookie, which neither the request it leads to nor a later one has.
TEST_WITH_SERVER(a_redirect_is_followed_and_no_cookie_is_kept) {
    static const char *const paths[] = {"/redirect/301", "/redirect/302", "/redirect/303", "/redirect/307",
                                        "/redirect/308", "/echo"};
    for (size_t i = 0; i < sizeof paths / sizeof *paths; i++) {
        cog_request request = get_from_server(paths[i]);
        check_received("GET", "/echo", request);
        CHECK(!strstr(read_text(request), "\ncookie:"));
        network_api->request_close(request);
    }
}

// The second answer is the server's own, though the first might be kept for 10 minutes.
TEST_WITH_SERVER(an_answer_a_cache_may_keep_is_asked_for_again) {
    check_text(200, "asked 1 times", get_from_server("/count/kept"));
    check_text(200, "asked 2 times", get_from_server("/count/kept"));
}

// As a browser follows them: a 303 is asked for with a GET, whatever was sent, and a 307 sends the same again.
TEST_WITH_SERVER(a_redirected_body_is_sent_again_after_a_307_and_not_after_a_303) {
    static const char *const methods[] = {"POST", "PUT", "PATCH"};
    for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
        cog_request request = send_and_wait((cog_request_desc){
            .url = format_server_url("http", "/redirect/303"), .method = methods[i], .body = {"score", 5}});
        check_received("GET", "/echo", request);
        CHECK(!strstr(read_text(request), "score"));
        network_api->request_close(request);

        request = send_and_wait((cog_request_desc){
            .url = format_server_url("http", "/redirect/307"), .method = methods[i], .body = {"score", 5}});
        check_received(methods[i], "/echo", request);
        CHECK(strstr(read_text(request), "\n\nscore"));
        network_api->request_close(request);
    }
}

TEST_WITH_SERVER(a_redirect_to_the_same_server_keeps_authorization_and_a_head) {
    cog_request_header authorization = {"Authorization", "Bearer 1"};
    cog_request request = send_and_wait((cog_request_desc){
        .url = format_server_url("http", "/redirect/307"), .headers = &authorization, .header_count = 1});
    check_received("GET", "/echo", request);
    CHECK(strstr(read_text(request), "\nauthorization: Bearer 1\n"));
    network_api->request_close(request);
    check_text(200, "", send_and_wait((cog_request_desc){.url = format_server_url("http", "/redirect/303"),
                                                         .method = "HEAD"}));
}

// A 401 that asks for a password is an answer as any other, and one given is not sent again unasked.
TEST_WITH_SERVER(no_credential_is_kept) {
    cog_request_header authorization = {"Authorization", "Basic cGxheWVyOjE="}; // player:1
    cog_request_desc desc = {.url = format_server_url("http", "/private")};
    check_text(401, "who is it?", send_and_wait(desc));
    desc.headers = &authorization, desc.header_count = 1;
    check_text(200, "welcome", send_and_wait(desc));
    check_text(401, "who is it?", get_from_server("/private"));
}

TEST_WITH_SERVER(an_answer_of_max_answer_bytes_arrives) {
    cog_request request = send_and_wait(
        (cog_request_desc){.url = format_server_url("http", "/bytes/100000"), .max_answer = 100000});
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK_EQ_UINT(100000, network_api->request_get_body(request).size);
    network_api->request_close(request);
}

// More than any client sends at once, so that some wait for the others, each getting its own answer.
TEST_WITH_SERVER(many_requests_at_once_each_get_their_own_answer) {
    cog_request requests[40];
    char path[64], text[64];
    for (int i = 0; i < 40; i++) {
        snprintf(path, sizeof path, "/status/%d", 500 + i); // no 407, which a client may take for a proxy's
        requests[i] = network_api->request_send(&(cog_request_desc){.url = format_server_url("http", path)});
    }
    for (int i = 0; i < 40; i++) {
        wait_for_request(requests[i]);
        snprintf(text, sizeof text, "status %d", 500 + i);
        check_text(500 + i, text, requests[i]);
    }
}

// More at once than a browser lets outlive its page, and then as much as it lets, again and again.
TEST_WITH_SERVER(requests_with_a_linger_arrive_whatever_their_bodies_total) {
    static unsigned char body[64 * 1024];
    cog_request_desc desc = {
        .url = format_server_url("http", "/size"), .method = "POST", .body = COG_BYTES(body), .linger = 1};
    cog_request requests[3];
    for (int i = 0; i < 3; i++) requests[i] = network_api->request_send(&desc);
    for (int i = 0; i < 3; i++) {
        wait_for_request(requests[i]);
        check_text(200, "65536 bytes", requests[i]);
    }
    for (int i = 0; i < 10; i++) check_text(200, "65536 bytes", send_and_wait(desc));
}

// ---- failures

// Sends desc, which fails: no status and no body, and one line logged, which says why after the url.
static void check_fails(cog_request_desc desc) {
    int count = warnings.count;
    cog_request request = send_and_wait(desc);
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK_EQ_INT(0, network_api->request_get_status(request));
    CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
    CHECK_EQ_INT(count + 1, warnings.count);
    char start[320];
    int length = snprintf(start, sizeof start, "network: GET %s: ", desc.url);
    CHECK(strncmp(start, warnings.last, (size_t)length) == 0);
    CHECK(strlen(warnings.last) > (size_t)length);
    network_api->request_close(request);
}

TEST_WITH_SERVER(a_refused_port_and_no_such_host_fail) {
    check_fails((cog_request_desc){.url = "http://127.0.0.1:1/"}); // nothing listens on port 1
    check_fails((cog_request_desc){.url = "http://no-such-host.invalid/"}); // a name that is never given: RFC 6761
}

TEST_WITH_SERVER(an_answer_that_does_not_come_in_time_fails) {
    check_fails((cog_request_desc){.url = format_server_url("http", "/hold/late"), .timeout = 0.25f});
    check_text(200, "cut", get_from_server("/ended/late"));
}

TEST_WITH_SERVER(an_answer_cut_before_its_end_fails) {
    check_fails((cog_request_desc){.url = format_server_url("http", "/cut/sized")});
    if (is_cut_between_pieces_told()) check_fails((cog_request_desc){.url = format_server_url("http", "/cut/pieces")});
}

// The second has no end, so it fails as it comes, and its connection is let go.
TEST_WITH_SERVER(an_answer_past_max_answer_fails) {
    check_fails((cog_request_desc){.url = format_server_url("http", "/bytes/100001"), .max_answer = 100000});
    CHECK(strstr(warnings.last, "its answer is larger than max_answer, 100000 bytes"));
    check_fails((cog_request_desc){.url = format_server_url("http", "/endless/large"), .max_answer = 100000});
    CHECK(strstr(warnings.last, "its answer is larger than max_answer, 100000 bytes"));
    check_text(200, "cut", get_from_server("/ended/large"));
}

TEST_WITH_SERVER(redirects_with_no_end_fail) {
    check_fails((cog_request_desc){.url = format_server_url("http", "/loop")});
}

// The same address answers over http://, so it is the certificate that is refused.
TEST_WITH_SERVER(a_certificate_no_one_trusts_is_refused) {
    check_fails((cog_request_desc){.url = format_server_url("https", "/status/200")});
    check_text(200, "status 200", get_from_server("/status/200"));
}

// ---- a close

TEST_WITH_SERVER(closing_a_request_in_flight_cancels_it_and_leaves_the_others) {
    cog_request_desc closed_desc = {.url = format_server_url("http", "/hold/closed")};
    cog_request_desc other_desc = {.url = format_server_url("http", "/hold/other")};
    cog_request closed = network_api->request_send(&closed_desc), other = network_api->request_send(&other_desc);
    check_text(200, "arrived", get_from_server("/arrived/closed"));
    check_text(200, "arrived", get_from_server("/arrived/other"));
    network_api->request_close(closed);
    check_text(200, "cut", get_from_server("/ended/closed"));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(other));
    network_api->request_close(other);
    check_text(200, "cut", get_from_server("/ended/other"));
    CHECK_EQ_INT(0, warnings.count);
}

// ---- https://api.github.com, the one server outside

// GitHub's address, where the server reaches it. Where it does not, "", with no_network printed, which skips the test.
static const char *find_github(void) {
    static char address[64];
    // As long as the system takes to say that nothing answers.
    cog_request request =
        send_and_wait((cog_request_desc){.url = format_server_url("http", "/github"), .timeout = 600});
    if (network_api->request_get_status(request) == 200) snprintf(address, sizeof address, "%s", read_text(request));
    else printf("%s", no_network);
    network_api->request_close(request);
    return address;
}

// Any answer: too many requests from here are answered with a 403.
TEST_WITH_SERVER(a_good_certificate_is_taken) {
    if (!*find_github()) return;
    cog_request_desc desc = {.url = "https://api.github.com/"};
#if defined(__APPLE__)
    // Else NSURLSession names the program, the system's version and the user's languages.
    cog_request_header headers[] = {{"User-Agent", "test"}, {"Accept-Language", "en"}};
    desc.headers = headers, desc.header_count = 2;
#endif
    cog_request request = send_and_wait(desc);
    CHECK_EQ_STR("", warnings.last);
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK(network_api->request_get_status(request) >= 200);
    CHECK(network_api->request_get_body(request).size > 0);
    network_api->request_close(request);
}

TEST_WITH_SERVER(a_certificate_of_another_name_is_refused) {
    const char *address = find_github();
    if (!*address) return;
    char url[128];
    snprintf(url, sizeof url, "https://%s/", address);
    check_fails((cog_request_desc){.url = url});
}
