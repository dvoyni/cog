// base's requests under a client of the test's own, in the place of the system's: what a client is handed, how it ends a
// request, what the game then reads, and when a request is freed (network/builtin/base/base.h).

#include "allocations.h"
#include "audio/builtin/audio.h"
#include "cog.h"
#include "network/builtin/base/base.h"
#include "platform/builtin/platform.h"
#include "test.h"

#include <string.h>

// ---- the test's client, which keeps the request it is handed until the test ends it

static cog_network_base_hooks kept_hooks;
static cog_network_request *handed_request; // the last one sent
static int cancel_count;

static void keep_request(cog_network_request *request) {
    handed_request = request;
}

static void count_cancel(cog_network_request *request) {
    if (request == handed_request && request->is_closed) cancel_count++;
}

static char logged[256]; // the last line at COG_LOG_WARN or above, after its level
static int log_count;

static void keep_log(void *, cog_log_level level, const char *message) {
    if (level < COG_LOG_WARN) return;
    log_count++;
    snprintf(logged, sizeof logged, "%d %s", level, message);
}

static void restore_hooks(void) {
    cog_network_hooks = kept_hooks;
}

static void use_test_client(void) {
    kept_hooks = cog_network_hooks;
    test_at_end(restore_hooks);
    cog_network_hooks = (cog_network_base_hooks){.send_request = keep_request, .cancel_request = count_cancel};
    handed_request = nullptr;
    cancel_count = log_count = 0;
    logged[0] = 0;
    core_api->on_log(keep_log, nullptr);
}

static cog_request send_plain(void) {
    return network_api->request_send(&(cog_request_desc){.url = "https://game.example/news"});
}

// ---- what a client is handed

TEST(a_client_is_handed_a_copy_of_the_whole_desc) {
    use_test_client();
    char url[] = "https://game.example:8443/score?token=1#top", method[] = "PATCH", type[] = "Content-Encoding",
         encoding[] = "gzip", authorization[] = "Authorization", token[] = "Bearer 1";
    unsigned char body[] = {0, 1, 2, 255};
    cog_request_header headers[] = {{type, encoding}, {authorization, token}, {"X-Empty", ""}};
    double before = core_api->get_time();
    cog_request request = network_api->request_send(&(cog_request_desc){
        .url = url, .method = method, .headers = headers, .header_count = 3, .body = COG_BYTES(body), .timeout = 0.25f,
        .max_answer = 100, .linger = 5});
    double after = core_api->get_time();
    CHECK(request.id != 0);
    CHECK(handed_request != nullptr);
    // What the game gave may change or go once the call returns.
    memset(url, 'x', sizeof url - 1);
    memset(method, 'x', sizeof method - 1);
    memset(type, 'x', sizeof type - 1);
    memset(encoding, 'x', sizeof encoding - 1);
    memset(authorization, 'x', sizeof authorization - 1);
    memset(token, 'x', sizeof token - 1);
    memset(headers, 0, sizeof headers);
    memset(body, 'x', sizeof body);

    const cog_request_desc *desc = &handed_request->desc;
    CHECK_EQ_STR("https://game.example:8443/score?token=1#top", desc->url);
    CHECK_EQ_STR("PATCH", desc->method);
    CHECK_EQ_UINT(3, desc->header_count);
    CHECK_EQ_STR("Content-Encoding", desc->headers[0].name);
    CHECK_EQ_STR("gzip", desc->headers[0].value);
    CHECK_EQ_STR("Authorization", desc->headers[1].name);
    CHECK_EQ_STR("Bearer 1", desc->headers[1].value);
    CHECK_EQ_STR("X-Empty", desc->headers[2].name);
    CHECK_EQ_STR("", desc->headers[2].value);
    CHECK_EQ_UINT(4, desc->body.size);
    CHECK(memcmp(desc->body.ptr, (unsigned char[]){0, 1, 2, 255}, 4) == 0);
    CHECK_EQ_FLOAT(0.25, desc->timeout, 0);
    CHECK_EQ_UINT(100, desc->max_answer);
    CHECK_EQ_FLOAT(5, desc->linger, 0);
    CHECK(handed_request->sent_at >= before && handed_request->sent_at <= after);
    CHECK(!handed_request->client);

    cog_network_request_finish(handed_request, 204);
    network_api->request_close(request);
}

TEST(a_desc_of_zeros_but_for_its_url_takes_the_defaults) {
    use_test_client();
    cog_request request = send_plain();
    const cog_request_desc *desc = &handed_request->desc;
    CHECK_EQ_STR("GET", desc->method);
    CHECK_EQ_UINT(0, desc->header_count);
    CHECK_EQ_UINT(0, desc->body.size);
    CHECK_EQ_PTR(nullptr, desc->body.ptr);
    CHECK_EQ_FLOAT(30, desc->timeout, 0);
    CHECK_EQ_UINT(16 * 1024 * 1024, desc->max_answer);
    CHECK_EQ_FLOAT(0, desc->linger, 0);
    cog_network_request_finish(handed_request, 200);
    network_api->request_close(request);
}

TEST(a_method_is_handed_in_capitals_however_it_is_written) {
    use_test_client();
    static const char *const methods[][2] = {{"get", "GET"}, {"Head", "HEAD"}, {"post", "POST"}, {"puT", "PUT"},
                                             {"delete", "DELETE"}, {"options", "OPTIONS"}, {"patch", "PATCH"}};
    for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
        cog_request request =
            network_api->request_send(&(cog_request_desc){.url = "http://localhost/", .method = methods[i][0]});
        CHECK_EQ_STR(methods[i][1], handed_request->desc.method);
        cog_network_request_finish(handed_request, 200);
        network_api->request_close(request);
    }
}

TEST(a_good_url_is_handed_as_it_is) {
    use_test_client();
    static const char *const urls[] = {
        "https://game.example",      "HTTPS://Game.Example",       "http://127.0.0.1:65535",
        "http://[::1]:8080/a",       "http://localhost?q=1",       "https://my_game-1.example/#top",
        "https://a.example/%C3%B6?a=b&c=(d)*e;f,g'h!i$j~k@l:m/n?o+p",
    };
    for (size_t i = 0; i < sizeof urls / sizeof *urls; i++) {
        cog_request request = network_api->request_send(&(cog_request_desc){.url = urls[i]});
        CHECK(request.id != 0);
        CHECK_EQ_STR(urls[i], handed_request->desc.url);
        cog_network_request_finish(handed_request, 200);
        network_api->request_close(request);
    }
}

// A name that only begins as a forbidden one, and an overriding method no browser forbids.
TEST(a_header_no_browser_forbids_is_handed_on) {
    use_test_client();
    cog_request_header headers[] = {{"Hosting", "1"}, {"Second", "1"}, {"Proxy", "1"}, {"User-Agent", "game"},
                                    {"X-HTTP-Method-Override", "PATCH, ,TRACER"}, {"X-Tab", "a\tb"}};
    cog_request request = network_api->request_send(
        &(cog_request_desc){.url = "https://game.example/", .headers = headers, .header_count = 6});
    CHECK(request.id != 0);
    CHECK_EQ_STR("PATCH, ,TRACER", handed_request->desc.headers[4].value);
    cog_network_request_finish(handed_request, 200);
    network_api->request_close(request);
}

// ---- an answer

TEST(an_answer_in_pieces_is_read_whole_once_ready) {
    use_test_client();
    cog_request request = send_plain();
    CHECK(cog_network_request_add_answer(handed_request, "four", 4));
    CHECK(cog_network_request_add_answer(handed_request, "", 0));
    CHECK(cog_network_request_add_answer(handed_request, " oh", 3));
    CHECK(cog_network_request_add_answer(handed_request, " four", 5));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(request));
    CHECK_EQ_INT(0, network_api->request_get_status(request));
    CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
    cog_network_request_finish(handed_request, 404);
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK_EQ_INT(404, network_api->request_get_status(request));
    cog_bytes body = network_api->request_get_body(request);
    CHECK_EQ_UINT(12, body.size);
    CHECK(memcmp(body.ptr, "four oh four", 12) == 0);
    CHECK_EQ_INT(0, log_count);
    network_api->request_close(request);
    // Its client is done with it, so there is nothing to cancel.
    CHECK_EQ_INT(0, cancel_count);
}

TEST(an_answer_with_no_body_is_ready_with_an_empty_one) {
    use_test_client();
    cog_request request = send_plain();
    cog_network_request_finish(handed_request, 204);
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK_EQ_INT(204, network_api->request_get_status(request));
    CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
    network_api->request_close(request);
}

// Sends one whose answer may have 10 bytes, and gives it all of them.
static cog_request fill_answer(void) {
    cog_request request =
        network_api->request_send(&(cog_request_desc){.url = "https://game.example/news", .max_answer = 10});
    if (!cog_network_request_add_answer(handed_request, "0123456", 7) || !cog_network_request_add_answer(handed_request, "789", 3))
        return (cog_request){};
    return request;
}

TEST(an_answer_of_max_answer_bytes_is_ready_and_one_byte_more_fails) {
    use_test_client();
    cog_request request = fill_answer();
    cog_network_request_finish(handed_request, 200);
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    CHECK_EQ_UINT(10, network_api->request_get_body(request).size);
    network_api->request_close(request);

    // Whichever way the client ends it, whatever more it adds, and by a size no sum holds too.
    for (int fails = 0; fails < 2; fails++) {
        request = fill_answer();
        CHECK(!cog_network_request_add_answer(handed_request, "x", fails ? SIZE_MAX : 1));
        CHECK(!cog_network_request_add_answer(handed_request, "", 0));
        if (fails) cog_network_request_fail(handed_request, "the write was refused");
        else cog_network_request_finish(handed_request, 200);
        CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
        CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
        CHECK_EQ_INT(fails + 1, log_count);
        CHECK_EQ_STR("3 network: GET https://game.example/news: its answer is larger than max_answer, 10 bytes",
                     logged);
        network_api->request_close(request);
    }
}

// ---- a failure

TEST(a_failure_is_logged_as_a_warning_without_the_urls_query_and_sets_no_last_error) {
    use_test_client();
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    cog_request request =
        network_api->request_send(&(cog_request_desc){.url = "https://game.example/logs?token=1", .method = "POST"});
    CHECK(cog_network_request_add_answer(handed_request, "half", 4));
    cog_network_request_fail(handed_request, "cut after %d bytes", 4);
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    CHECK_EQ_INT(0, network_api->request_get_status(request));
    CHECK_EQ_UINT(0, network_api->request_get_body(request).size);
    CHECK_EQ_INT(1, log_count);
    CHECK_EQ_STR("3 network: POST https://game.example/logs: cut after 4 bytes", logged);
    CHECK_EQ_STR(before, core_api->get_last_error());
    network_api->request_close(request);
}

static void fail_at_once(cog_network_request *request) {
    cog_network_request_fail(request, "no client");
}

TEST(a_client_may_end_a_request_before_the_send_returns) {
    use_test_client();
    cog_network_hooks.send_request = fail_at_once;
    cog_request request = send_plain();
    CHECK(request.id != 0);
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    network_api->request_close(request);
}

// ---- a close

TEST(closing_a_request_in_flight_cancels_it_once_and_its_end_is_silent) {
    use_test_client();
    for (int fails = 0; fails < 2; fails++) {
        cog_request request = send_plain();
        CHECK(cog_network_request_add_answer(handed_request, "half", 4));
        network_api->request_close(request);
        CHECK_EQ_INT(fails + 1, cancel_count);
        // The client ends it in its own time, taking no more of the answer.
        CHECK(!cog_network_request_add_answer(handed_request, "more", 4));
        if (fails) cog_network_request_fail(handed_request, "cancelled");
        else cog_network_request_finish(handed_request, 200);
    }
    CHECK_EQ_INT(0, log_count);
}

// The others in flight, sent before and after it, go on.
TEST(ending_one_of_several_requests_leaves_the_others) {
    use_test_client();
    cog_request requests[3];
    cog_network_request *clients[3];
    for (int i = 0; i < 3; i++) {
        requests[i] = send_plain();
        clients[i] = handed_request;
    }
    cog_network_request_finish(clients[1], 201);
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(requests[0]));
    CHECK_EQ_INT(201, network_api->request_get_status(requests[1]));
    CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(requests[2]));
    cog_network_request_finish(clients[0], 200);
    cog_network_request_finish(clients[2], 202);
    CHECK_EQ_INT(200, network_api->request_get_status(requests[0]));
    CHECK_EQ_INT(202, network_api->request_get_status(requests[2]));
    for (int i = 0; i < 3; i++) network_api->request_close(requests[i]);
}

TEST(a_closed_request_is_stale) {
    use_test_client();
    cog_request request = send_plain();
    cog_network_request_finish(handed_request, 200);
    network_api->request_close(request);
    CHECK_EQ_INT(COG_REQUEST_FAILED, network_api->request_get_state(request));
    char expected[128];
    snprintf(expected, sizeof expected, "network_api->request_get_state: request 0x%016llx is stale",
             (unsigned long long)request.id);
    CHECK_EQ_STR(expected, core_api->get_last_error());
}

// ---- a quit and a suspend

static cog_request send_lingering(float linger) {
    return network_api->request_send(&(cog_request_desc){.url = "https://game.example/score", .linger = linger});
}

TEST(a_quit_cancels_each_request_in_flight_with_no_linger_once_and_its_end_is_silent) {
    use_test_client();
    network_api->request_close(send_plain());
    CHECK_EQ_INT(1, cancel_count);
    cog_network_request *closed_before = handed_request;
    cog_request request = send_plain();
    cog_network_wait_at_quit();
    CHECK_EQ_INT(2, cancel_count);
    cog_network_wait_at_quit();
    CHECK_EQ_INT(2, cancel_count);
    CHECK(!cog_network_request_add_answer(handed_request, "more", 4));

    // Closed after the quit, whether its client has ended it yet or not.
    network_api->request_close(request);
    CHECK_EQ_INT(2, cancel_count);
    cog_network_request_fail(handed_request, "cancelled");
    cog_network_request_fail(closed_before, "cancelled");
    CHECK_EQ_INT(0, log_count);
}

// On the web, whose page cannot wait, it goes on.
TEST(a_quit_cancels_a_request_once_its_linger_has_run_out) {
    use_test_client();
    constexpr float linger = 0.05f;
    cog_request request = send_lingering(linger);
    double start = core_api->get_time();
    cog_network_wait_at_quit();
#if defined(__wasm__)
    CHECK_EQ_INT(0, cancel_count);
    (void)start;
#else
    CHECK_EQ_INT(1, cancel_count);
    CHECK(core_api->get_time() - start >= linger);
#endif
    cog_network_request_fail(handed_request, "cancelled");
    network_api->request_close(request);
}

// Its client goes on with it until it has been told to stop, so a quit that waited for it would wait its linger out.
TEST(a_quit_waits_for_no_request_the_game_closed) {
    use_test_client();
    network_api->request_close(send_lingering(1e6f));
    cog_network_wait_at_quit();
    CHECK_EQ_INT(1, cancel_count);
    cog_network_request_fail(handed_request, "cancelled");
}

static void quit_while_sending(cog_network_request *request) {
    keep_request(request);
    cog_network_wait_at_quit();
}

TEST(a_quit_cancels_no_request_before_its_client_has_been_handed_it) {
    use_test_client();
    cog_network_hooks.send_request = quit_while_sending;
    cog_request request = send_plain();
    CHECK_EQ_INT(0, cancel_count);
    cog_network_request_finish(handed_request, 200);
    CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(request));
    network_api->request_close(request);
}

TEST(a_suspend_waits_no_longer_than_it_may_and_cancels_nothing) {
    use_test_client();
    cog_request requests[2];
    cog_network_request *clients[2];
    requests[0] = send_lingering(1e6f);
    clients[0] = handed_request;
    requests[1] = send_plain();
    clients[1] = handed_request;
    cog_network_wait_at_suspend(0.05);
    CHECK_EQ_INT(0, cancel_count);
    for (int i = 0; i < 2; i++) {
        CHECK_EQ_INT(COG_REQUEST_PENDING, network_api->request_get_state(requests[i]));
        cog_network_request_finish(clients[i], 200);
        CHECK_EQ_INT(COG_REQUEST_READY, network_api->request_get_state(requests[i]));
        network_api->request_close(requests[i]);
    }
}

// The builtins' order: the sound has stopped by the time network's shutdown drops a request.

static bool had_mix_in_body, had_mix_at_cancel;

static void note_mix(cog_network_request *request) {
    had_mix_at_cancel = cog_audio_is_without_device();
    count_cancel(request);
    cog_network_request_fail(request, "cancelled");
}

static cog_gfx_texture acquire_none(void) {
    return (cog_gfx_texture){};
}

static int leave_a_request_in_flight(void *) {
    had_mix_in_body = cog_audio_is_without_device();
    send_plain();
    return 0;
}

TEST_CHILD(quits_with_the_builtins) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_network_hooks = (cog_network_base_hooks){.send_request = keep_request, .cancel_request = note_mix};
    cog_hooks.acquire = acquire_none;
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){.offscreen = true, .no_audio = true}, leave_a_request_in_flight,
                                 nullptr));
    CHECK_EQ_INT(1, cancel_count);
    CHECK(had_mix_in_body);
    CHECK(!had_mix_at_cancel);
}

TEST(the_sound_has_stopped_before_networks_shutdown) {
    struct test_child child;
    SPAWN(quits_with_the_builtins, &child);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- a request's memory, and its two owners at once

static void end_on_cancel(cog_network_request *request) {
    cog_network_request_fail(request, "cancelled");
}

enum { raced_count = 4096 };

static cog_request raced_handles[raced_count];
static cog_network_request *raced_requests[raced_count];
static uint32_t raced_frees[raced_count];

static void count_raced_free(void *ptr) {
    for (int i = 0; i < raced_count; i++)
        if (ptr == raced_requests[i]) __atomic_add_fetch(&raced_frees[i], 1, __ATOMIC_RELAXED);
}

// The client's end of a request and the game's close of it, an item each, next to each other so that they run at once.
static bool end_or_close(void *, uint32_t index) {
    uint32_t i = index / 2;
    if (index % 2) network_api->request_close(raced_handles[i]);
    else cog_network_request_finish(raced_requests[i], 200);
    return true;
}

// The client's end of every request, as a quit cancels them.
static bool end_raced(void *, uint32_t index) {
    cog_network_request_finish(raced_requests[index], 200);
    return true;
}

// Each request is freed once, after both have let it go, whichever is first, and none twice or too soon.
TEST_CHILD(frees_each_request_once) {
    test_compose_counting_core();
    cog_network_hooks = (cog_network_base_hooks){.send_request = keep_request, .cancel_request = count_cancel};
    core_api->log(COG_LOG_INFO, "whatever a first line allocates");
    int64_t before = test_allocations_count_live();

    cog_request ended_first = send_plain();
    cog_network_request_add_answer(handed_request, "answer", 6);
    cog_network_request_finish(handed_request, 200);
    CHECK_EQ_INT(before + 3, test_allocations_count_live()); // the request, its answer, and the table's first slots
    network_api->request_close(ended_first);
    before++;
    CHECK_EQ_INT(before, test_allocations_count_live());

    network_api->request_close(send_plain());
    CHECK_EQ_INT(before + 1, test_allocations_count_live());
    cog_network_request_finish(handed_request, 200);
    CHECK_EQ_INT(before, test_allocations_count_live());

    cog_network_hooks.cancel_request = end_on_cancel;
    network_api->request_close(send_plain());
    CHECK_EQ_INT(before, test_allocations_count_live());
    // A quit's cancel leaves the game its handle.
    cog_request dropped = send_plain();
    cog_network_wait_at_quit();
    CHECK_EQ_INT(before + 1, test_allocations_count_live());
    network_api->request_close(dropped);
    CHECK_EQ_INT(before, test_allocations_count_live());
    cog_network_hooks.cancel_request = count_cancel;

    for (int i = 0; i < raced_count; i++) {
        raced_handles[i] = send_plain();
        raced_requests[i] = handed_request;
    }
    test_allocations.on_free = count_raced_free;
    cog_job job = core_api->job_run(end_or_close, nullptr, raced_count * 2, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    test_allocations.on_free = nullptr;
    for (int i = 0; i < raced_count; i++) CHECK_EQ_UINT(1, raced_frees[i]);

    memset(raced_frees, 0, sizeof raced_frees);
    for (int i = 0; i < raced_count; i++) {
        raced_handles[i] = send_plain();
        raced_requests[i] = handed_request;
    }
    test_allocations.on_free = count_raced_free;
    job = core_api->job_run(end_raced, nullptr, raced_count, COG_JOB_HIGH);
    cog_network_wait_at_quit();
    core_api->job_wait(job);
    core_api->job_release(job);
    for (int i = 0; i < raced_count; i++) CHECK_EQ_UINT(0, raced_frees[i]);
    for (int i = 0; i < raced_count; i++) network_api->request_close(raced_handles[i]);
    test_allocations.on_free = nullptr;
    for (int i = 0; i < raced_count; i++) CHECK_EQ_UINT(1, raced_frees[i]);
}

TEST(a_request_is_freed_once_both_its_client_and_the_game_have_let_it_go) {
    struct test_child child;
    SPAWN(frees_each_request_once, &child);
    CHECK_EQ_INT(0, child.exit_code);
}
