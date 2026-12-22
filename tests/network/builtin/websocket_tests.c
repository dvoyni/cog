// base's WebSockets under a client of the test's own, in the place of the system's: what a client is handed, the
// messages it takes and gives, their limits, how it ends a WebSocket, what the game then reads, what a quit does to
// one, and when one is freed (network/builtin/base/base.h).

#include "allocations.h"
#include "cog.h"
#include "network/builtin/base/base.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

// ---- the test's client, which keeps the WebSocket it is handed until the test ends it

static cog_network_base_hooks kept_hooks;
static cog_network_websocket *handed_websocket; // the last one opened
static int send_count, close_count, close_code;

static void keep_websocket(cog_network_websocket *websocket) {
    handed_websocket = websocket;
}

static void count_send(cog_network_websocket *) {
    __atomic_add_fetch(&send_count, 1, __ATOMIC_RELAXED);
}

static void count_close(cog_network_websocket *websocket, int code) {
    if (websocket != handed_websocket || !websocket->is_closed_by_game) return;
    close_count++;
    close_code = code;
}

static const cog_network_base_hooks test_hooks = {
    .open_websocket = keep_websocket, .send_websocket = count_send, .close_websocket = count_close};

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
    cog_network_hooks = test_hooks;
    handed_websocket = nullptr;
    send_count = close_count = close_code = log_count = 0;
    logged[0] = 0;
    core_api->on_log(keep_log, nullptr);
}

static cog_websocket open_plain(void) {
    return network_api->websocket_open(&(cog_websocket_desc){.url = "wss://game.example/play"});
}

// Ends the last one opened, whose handle websocket is, as its client, and closes it as the game.
static void end_and_close(cog_websocket websocket) {
    cog_network_websocket_end(handed_websocket, 1000, "");
    network_api->websocket_close(websocket);
}

static bool send_text(cog_websocket websocket, const char *text) {
    return network_api->websocket_send(websocket, (cog_bytes){text, strlen(text)}, true);
}

static void add_text(const char *text) {
    cog_network_websocket_add_received(handed_websocket, text, strlen(text), true, true);
}

// Whether the game's next message is text, or binary, holding what expected does.
static bool receives(cog_websocket websocket, const char *expected, bool is_text) {
    cog_websocket_message message;
    if (!network_api->websocket_receive(websocket, &message)) return false;
    return message.is_text == is_text && message.data.size == strlen(expected) &&
           memcmp(message.data.ptr, expected, message.data.size) == 0;
}

static bool receives_none(cog_websocket websocket) {
    cog_websocket_message message;
    return !network_api->websocket_receive(websocket, &message) && !message.data.ptr && !message.data.size;
}

// Whether the message the client takes next is text, or binary, holding what expected does. It finishes it.
static bool takes(const char *expected, bool is_text) {
    cog_network_message *message = cog_network_websocket_take_unsent(handed_websocket);
    if (!message) return false;
    bool is_expected = message->is_text == is_text && message->size == strlen(expected) &&
                       memcmp(message->bytes, expected, message->size) == 0;
    cog_network_websocket_finish_unsent(handed_websocket, message);
    return is_expected;
}

// ---- what a client is handed

TEST(a_websockets_client_is_handed_a_copy_of_the_whole_desc) {
    use_test_client();
    char url[] = "ws://game.example:8080/play?token=1";
    double before = core_api->get_time();
    cog_websocket websocket =
        network_api->websocket_open(&(cog_websocket_desc){.url = url, .timeout = 0.25f, .max_unread = 100});
    double after = core_api->get_time();
    CHECK(websocket.id != 0);
    memset(url, 'x', sizeof url - 1);
    CHECK_EQ_STR("ws://game.example:8080/play?token=1", handed_websocket->desc.url);
    CHECK_EQ_FLOAT(0.25, handed_websocket->desc.timeout, 0);
    CHECK_EQ_UINT(100, handed_websocket->desc.max_unread);
    CHECK(handed_websocket->called_at >= before && handed_websocket->called_at <= after);
    CHECK(!handed_websocket->client);
    CHECK_EQ_INT(COG_WEBSOCKET_CONNECTING, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(0, network_api->websocket_get_close_code(websocket));
    end_and_close(websocket);
}

TEST(a_websocket_desc_of_zeros_but_for_its_url_takes_the_defaults) {
    use_test_client();
    cog_websocket websocket = open_plain();
    CHECK_EQ_FLOAT(30, handed_websocket->desc.timeout, 0);
    CHECK_EQ_UINT(16 * 1024 * 1024, handed_websocket->desc.max_unread);
    end_and_close(websocket);
}

// ---- receiving

TEST(messages_are_received_oldest_first_each_whole_and_marked_text_or_binary) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK(receives_none(websocket));
    add_text("one");
    cog_network_websocket_add_received(handed_websocket, "\0\1\377", 3, false, true);
    CHECK(receives(websocket, "one", true));
    cog_websocket_message message;
    CHECK(network_api->websocket_receive(websocket, &message));
    CHECK(!message.is_text);
    CHECK_EQ_UINT(3, message.data.size);
    CHECK(memcmp(message.data.ptr, "\0\1\377", 3) == 0);
    CHECK(receives_none(websocket));
    // One of no bytes is a message too.
    cog_network_websocket_add_received(handed_websocket, nullptr, 0, true, true);
    CHECK(receives(websocket, "", true));
    CHECK(receives_none(websocket));
    end_and_close(websocket);
}

TEST(a_message_in_pieces_is_received_whole_once_its_last_has_come) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    cog_network_websocket_add_received(handed_websocket, "four", 4, true, false);
    cog_network_websocket_add_received(handed_websocket, "", 0, true, false);
    cog_network_websocket_add_received(handed_websocket, " oh", 3, true, false);
    CHECK(receives_none(websocket));
    cog_network_websocket_add_received(handed_websocket, " four", 5, true, true);
    cog_network_websocket_add_received(handed_websocket, "next", 4, false, false);
    cog_network_websocket_add_received(handed_websocket, "", 0, false, true);
    CHECK(receives(websocket, "four oh four", true));
    CHECK(receives(websocket, "next", false));
    end_and_close(websocket);
}

TEST(a_messages_bytes_stay_until_the_next_receive_whatever_comes_meanwhile) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    add_text("one");
    cog_websocket_message message;
    CHECK(network_api->websocket_receive(websocket, &message));
    add_text("two");
    CHECK(send_text(websocket, "three"));
    cog_network_websocket_end(handed_websocket, 1000, "");
    CHECK_EQ_UINT(3, message.data.size);
    CHECK(memcmp(message.data.ptr, "one", 3) == 0);
    network_api->websocket_close(websocket);
}

TEST(what_came_before_a_close_is_received_after_it_but_for_half_a_message) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    add_text("one");
    add_text("the last word");
    cog_network_websocket_add_received(handed_websocket, "half", 4, true, false);
    cog_network_websocket_end(handed_websocket, 4001, "banned");
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(4001, network_api->websocket_get_close_code(websocket));
    CHECK(receives(websocket, "one", true));
    CHECK(receives(websocket, "the last word", true));
    CHECK(receives_none(websocket));
    network_api->websocket_close(websocket);
}

// ---- max_unread

// What each message that waits counts beside its bytes.
constexpr size_t kept_size = sizeof(cog_network_message);

static bool add_bytes(size_t size, bool is_last) {
    static const unsigned char bytes[100];
    return cog_network_websocket_add_received(handed_websocket, bytes, size, false, is_last);
}

static cog_websocket open_with_100_unread(void) {
    cog_websocket websocket =
        network_api->websocket_open(&(cog_websocket_desc){.url = "wss://game.example/play?token=1", .max_unread = 100});
    cog_network_websocket_set_open(handed_websocket);
    return websocket;
}

static void take_bytes(cog_websocket websocket, size_t size) {
    cog_websocket_message message;
    CHECK(network_api->websocket_receive(websocket, &message));
    CHECK_EQ_UINT(size, message.data.size);
}

static const char past_max_unread[] = "3 network: WebSocket wss://game.example/play closed with 1006: more than "
                                      "max_unread, 100 bytes, would wait for the game";

TEST(up_to_max_unread_bytes_wait_and_what_the_game_takes_makes_room) {
    use_test_client();
    cog_websocket websocket = open_with_100_unread();
    CHECK(add_bytes(100, true));
    take_bytes(websocket, 100);
    CHECK(add_bytes(60, true));
    CHECK(add_bytes(30 - kept_size, false));
    CHECK(add_bytes(10, true));
    take_bytes(websocket, 60);
    CHECK(add_bytes(60, true));
    take_bytes(websocket, 40 - kept_size);
    take_bytes(websocket, 60);
    CHECK_EQ_INT(0, log_count);
    end_and_close(websocket);
}

TEST(past_max_unread_the_client_is_told_to_end_it_and_the_game_reads_1006_and_what_waited) {
    use_test_client();
    cog_websocket websocket = open_with_100_unread();
    CHECK(add_bytes(60, true));
    CHECK(!add_bytes(41 - kept_size, true));
    // Room for it comes too late: a message is missing by then.
    take_bytes(websocket, 60);
    CHECK(!add_bytes(1, true));
    CHECK(receives_none(websocket));
    cog_network_websocket_end(handed_websocket, 1000, "the client's own reason");
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(websocket));
    CHECK_EQ_STR(past_max_unread, logged);
    network_api->websocket_close(websocket);

    // Its pieces count before the last has come.
    websocket = open_with_100_unread();
    CHECK(add_bytes(60, true));
    CHECK(add_bytes(40 - kept_size, false));
    CHECK(!add_bytes(1, false));
    logged[0] = 0;
    cog_network_websocket_end(handed_websocket, 1006, "");
    CHECK_EQ_STR(past_max_unread, logged);
    take_bytes(websocket, 60);
    CHECK(receives_none(websocket));
    network_api->websocket_close(websocket);
}

TEST(messages_of_no_bytes_without_end_meet_max_unread_too) {
    use_test_client();
    cog_websocket websocket = open_with_100_unread();
    size_t count = 0;
    while (add_bytes(0, true)) count++;
    CHECK_EQ_UINT(100 / kept_size + 1, count);
    for (size_t i = 0; i < count; i++) take_bytes(websocket, 0);
    CHECK(receives_none(websocket));
    cog_network_websocket_end(handed_websocket, 1006, "");
    CHECK_EQ_STR(past_max_unread, logged);
    network_api->websocket_close(websocket);
}

TEST(what_arrives_once_the_game_closed_it_waits_for_nobody_and_is_past_no_limit) {
    use_test_client();
    network_api->websocket_close(open_with_100_unread());
    CHECK(add_bytes(100, true));
    CHECK(add_bytes(100, true));
    cog_network_websocket_end(handed_websocket, 1000, "");
    CHECK_EQ_INT(0, log_count);
}

// ---- sending

TEST(what_is_sent_while_connecting_waits_in_order_and_is_told_to_the_client_only_once_open) {
    use_test_client();
    cog_websocket websocket = open_plain();
    char text[] = "one";
    CHECK(send_text(websocket, text));
    memset(text, 'x', 3);
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"\xff", 1}, false));
    CHECK_EQ_INT(0, send_count);
    CHECK_EQ_UINT(4, network_api->websocket_get_unsent(websocket));
    cog_network_websocket_set_open(handed_websocket);
    CHECK(takes("one", true));
    CHECK(takes("\xff", false));
    CHECK(!cog_network_websocket_take_unsent(handed_websocket));

    CHECK(send_text(websocket, "h\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80 \xed\x9f\xbf \xf4\x8f\xbf\xbf"));
    CHECK(network_api->websocket_send(websocket, (cog_bytes){}, true));
    CHECK_EQ_INT(2, send_count);
    CHECK(takes("h\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80 \xed\x9f\xbf \xf4\x8f\xbf\xbf", true));
    CHECK(takes("", true));
    end_and_close(websocket);
}

// A client may take the second before it finishes the first, and finish them in any order.
TEST(a_message_taken_counts_as_unsent_until_the_client_finishes_it) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    send_text(websocket, "one");
    send_text(websocket, "three");
    cog_network_message *first = cog_network_websocket_take_unsent(handed_websocket);
    cog_network_message *second = cog_network_websocket_take_unsent(handed_websocket);
    CHECK_EQ_UINT(8, network_api->websocket_get_unsent(websocket));
    cog_network_websocket_finish_unsent(handed_websocket, second);
    CHECK_EQ_UINT(3, network_api->websocket_get_unsent(websocket));
    cog_network_websocket_finish_unsent(handed_websocket, first);
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    end_and_close(websocket);
}

TEST(a_send_with_more_than_16_mb_unsent_returns_false_in_silence_until_some_has_gone_out) {
    use_test_client();
    constexpr size_t limit = 16 * 1024 * 1024;
    unsigned char *bytes = calloc(1, limit);
    CHECK(bytes);
    cog_websocket websocket = open_plain();
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    // The first two while it connects.
    CHECK(network_api->websocket_send(websocket, (cog_bytes){bytes, limit - kept_size}, false));
    CHECK(send_text(websocket, "!"));
    CHECK(!send_text(websocket, "no"));
    CHECK_EQ_UINT(limit - kept_size + 1, network_api->websocket_get_unsent(websocket));
    cog_network_websocket_set_open(handed_websocket);
    CHECK(!send_text(websocket, "no"));
    CHECK_EQ_INT(0, send_count);
    CHECK_EQ_INT(0, log_count);
    CHECK_EQ_STR(before, core_api->get_last_error());

    cog_network_websocket_finish_unsent(handed_websocket, cog_network_websocket_take_unsent(handed_websocket));
    CHECK_EQ_UINT(1, network_api->websocket_get_unsent(websocket));
    CHECK(send_text(websocket, "yes"));
    CHECK(takes("!", true));
    CHECK(takes("yes", true));
    end_and_close(websocket);
    free(bytes);
}

TEST(messages_of_no_bytes_unsent_without_end_meet_the_limit_too) {
    use_test_client();
    cog_websocket websocket = open_plain();
    size_t count = 0;
    while (send_text(websocket, "")) count++;
    CHECK_EQ_UINT(16 * 1024 * 1024 / kept_size + 1, count);
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    cog_network_websocket_set_open(handed_websocket);
    // One taken counts until it is finished, and what they have left makes room.
    cog_network_message *first = cog_network_websocket_take_unsent(handed_websocket);
    CHECK(!send_text(websocket, ""));
    cog_network_websocket_finish_unsent(handed_websocket, first);
    CHECK(send_text(websocket, ""));
    CHECK(!send_text(websocket, ""));
    end_and_close(websocket);
}

static size_t handed_over_size;

static size_t get_handed_over_size(const cog_network_websocket *websocket) {
    return websocket == handed_websocket ? handed_over_size : 0;
}

TEST(what_a_client_has_handed_over_to_a_system_that_counts_it_itself_is_unsent_too) {
    use_test_client();
    cog_network_hooks.count_handed_over_bytes = get_handed_over_size;
    handed_over_size = 16 * 1024 * 1024 - 2;
    cog_websocket websocket = open_plain();
    CHECK(send_text(websocket, "one"));
    CHECK_EQ_UINT(3, network_api->websocket_get_unsent(websocket)); // it is not asked while it connects
    cog_network_websocket_set_open(handed_websocket);
    CHECK_EQ_UINT(handed_over_size + 3, network_api->websocket_get_unsent(websocket));
    CHECK(!send_text(websocket, "two"));
    handed_over_size = 10;
    CHECK(send_text(websocket, "two"));
    CHECK_EQ_UINT(16, network_api->websocket_get_unsent(websocket));
    CHECK(takes("one", true));
    CHECK(takes("two", true));
    cog_network_websocket_end(handed_websocket, 1000, "");
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    network_api->websocket_close(websocket);
}

TEST(a_send_once_closed_returns_false_in_silence_and_nothing_is_left_unsent) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    CHECK(send_text(websocket, "one"));
    cog_network_websocket_end(handed_websocket, 1000, "");
    char before[256];
    snprintf(before, sizeof before, "%s", core_api->get_last_error());
    log_count = 0;
    CHECK(!send_text(websocket, "two"));
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    CHECK_EQ_INT(1, send_count);
    CHECK_EQ_INT(0, log_count);
    CHECK_EQ_STR(before, core_api->get_last_error());
    network_api->websocket_close(websocket);
}

// ---- an end

TEST(an_end_is_logged_as_a_warning_with_its_code_without_the_urls_query) {
    use_test_client();
    cog_websocket websocket =
        network_api->websocket_open(&(cog_websocket_desc){.url = "wss://game.example/play?token=1"});
    cog_network_websocket_end(handed_websocket, 1006, "no such host as %s", "game.example");
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(websocket));
    CHECK_EQ_INT(1, log_count);
    CHECK_EQ_STR("3 network: WebSocket wss://game.example/play closed with 1006: no such host as game.example", logged);
    network_api->websocket_close(websocket);
    // Its client is done with it, so there is nothing to close.
    CHECK_EQ_INT(0, close_count);

    websocket = open_plain();
    cog_network_websocket_end(handed_websocket, 1001, "%s", "");
    CHECK_EQ_STR("3 network: WebSocket wss://game.example/play closed with 1001", logged);
    network_api->websocket_close(websocket);
}

TEST(a_reason_is_logged_without_what_no_log_should_print) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_end(handed_websocket, 4000, "%s",
                              "caf\xc3\xa9\r\n\t\x1b[31m \x7f\xc2\x80\xc2\x9b\xc2\xa0\xe2\x82\xac\x9b\xff!\xc3");
    CHECK_EQ_STR("3 network: WebSocket wss://game.example/play closed with 4000: "
                 "caf\xc3\xa9[31m \xc2\xa0\xe2\x82\xac!", logged);
    network_api->websocket_close(websocket);
}

static void end_at_once(cog_network_websocket *websocket) {
    cog_network_websocket_end(websocket, 1006, "no client");
}

TEST(a_client_may_end_a_websocket_before_the_open_returns) {
    use_test_client();
    cog_network_hooks.open_websocket = end_at_once;
    cog_websocket websocket = open_plain();
    CHECK(websocket.id != 0);
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    network_api->websocket_close(websocket);
}

TEST(ending_one_of_several_websockets_leaves_the_others) {
    use_test_client();
    cog_websocket websockets[3];
    cog_network_websocket *clients[3];
    for (int i = 0; i < 3; i++) {
        websockets[i] = open_plain();
        clients[i] = handed_websocket;
    }
    cog_network_websocket_end(clients[1], 4001, "");
    CHECK_EQ_INT(COG_WEBSOCKET_CONNECTING, network_api->websocket_get_state(websockets[0]));
    CHECK_EQ_INT(4001, network_api->websocket_get_close_code(websockets[1]));
    CHECK_EQ_INT(COG_WEBSOCKET_CONNECTING, network_api->websocket_get_state(websockets[2]));
    cog_network_websocket_end(clients[0], 4000, "");
    cog_network_websocket_end(clients[2], 4002, "");
    CHECK_EQ_INT(4000, network_api->websocket_get_close_code(websockets[0]));
    CHECK_EQ_INT(4002, network_api->websocket_get_close_code(websockets[2]));
    for (int i = 0; i < 3; i++) network_api->websocket_close(websockets[i]);
}

// ---- a close by the game

TEST(closing_a_websocket_leaves_its_client_to_send_the_rest_and_close_with_1000_in_silence) {
    use_test_client();
    for (int opens = 0; opens < 2; opens++) {
        cog_websocket websocket = open_plain();
        if (opens) cog_network_websocket_set_open(handed_websocket);
        CHECK(send_text(websocket, "bye"));
        close_code = 0;
        network_api->websocket_close(websocket);
        CHECK_EQ_INT(opens + 1, close_count);
        CHECK_EQ_INT(1000, close_code);
        CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket)); // stale
        CHECK(!send_text(websocket, "more"));
        if (!opens) cog_network_websocket_set_open(handed_websocket);
        CHECK(takes("bye", true));
        CHECK(!cog_network_websocket_take_unsent(handed_websocket));
        add_text("too late");
        log_count = 0; // the stale calls'
        cog_network_websocket_end(handed_websocket, 1000, "bye");
        CHECK_EQ_INT(0, log_count);
    }
}

// ---- a quit and a suspend

#if defined(__wasm__)
constexpr int quit_code = 1000; // a page may send no other
#else
constexpr int quit_code = 1001;
#endif

static cog_job ending_job;

static bool end_closed(void *payload, uint32_t) {
    cog_network_websocket_end(payload, quit_code, "bye");
    return true;
}

// The client's end comes from a thread of its own.
static void end_on_close(cog_network_websocket *websocket, int code) {
    count_close(websocket, code);
    ending_job = core_api->job_run(end_closed, websocket, 1, COG_JOB_HIGH);
}

TEST(a_quit_closes_a_websocket_once_in_silence_and_waits_for_its_end) {
    use_test_client();
    cog_network_hooks.close_websocket = end_on_close;
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    cog_network_wait_at_quit();
    CHECK_EQ_INT(1, close_count);
    CHECK_EQ_INT(quit_code, close_code);
    core_api->job_wait(ending_job);
    core_api->job_release(ending_job);
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(quit_code, network_api->websocket_get_close_code(websocket));
    network_api->websocket_close(websocket);
    CHECK_EQ_INT(1, close_count);
    CHECK_EQ_INT(0, log_count);
}

// The one closed before the quit is waited for, and neither is told twice. On the web, whose page cannot wait, none is.
TEST(a_quits_wait_for_websockets_that_do_not_end_is_over_after_a_second) {
    use_test_client();
    cog_websocket closed_before = open_plain();
    cog_network_websocket *closed_client = handed_websocket;
    network_api->websocket_close(closed_before);
    CHECK_EQ_INT(1000, close_code);
    double start = core_api->get_time();
    cog_network_wait_at_quit();
#if !defined(__wasm__)
    CHECK(core_api->get_time() - start >= 1);
#endif
    CHECK_EQ_INT(1, close_count);

    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    start = core_api->get_time();
    cog_network_wait_at_quit();
#if !defined(__wasm__)
    CHECK(core_api->get_time() - start >= 1);
#endif
    CHECK_EQ_INT(2, close_count);
    CHECK_EQ_INT(quit_code, close_code);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    network_api->websocket_close(websocket);
    CHECK_EQ_INT(2, close_count);
    cog_network_websocket_end(handed_websocket, 1006, "dropped");
    cog_network_websocket_end(closed_client, 1006, "dropped");
    (void)start;
}

static void quit_while_opening(cog_network_websocket *websocket) {
    keep_websocket(websocket);
    cog_network_wait_at_quit();
}

TEST(a_quit_closes_no_websocket_before_its_client_has_been_handed_it) {
    use_test_client();
    cog_network_hooks.open_websocket = quit_while_opening;
    cog_websocket websocket = open_plain();
    CHECK_EQ_INT(0, close_count);
    end_and_close(websocket);
}

TEST(a_suspend_leaves_a_websocket_alone_and_what_arrives_meanwhile_waits) {
    use_test_client();
    cog_websocket websocket = open_plain();
    cog_network_websocket_set_open(handed_websocket);
    cog_network_wait_at_suspend(1e6);
    add_text("meanwhile");
    CHECK_EQ_INT(0, close_count);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK(receives(websocket, "meanwhile", true));
    end_and_close(websocket);
}

// ---- a WebSocket's memory, and its two owners at once

enum { raced_count = 4096 };

static cog_websocket raced_handles[raced_count];
static cog_network_websocket *raced_websockets[raced_count];
static uint32_t raced_frees[raced_count];

static void count_raced_free(void *ptr) {
    for (int i = 0; i < raced_count; i++)
        if (ptr == raced_websockets[i]) __atomic_add_fetch(&raced_frees[i], 1, __ATOMIC_RELAXED);
}

static void ignore_close(cog_network_websocket *, int) {}

// The client's end of a WebSocket, the game's send on it and its close of it, an item each, next to each other so that
// they run at once.
static bool end_send_or_close(void *, uint32_t index) {
    uint32_t i = index / 3;
    if (index % 3 == 0) cog_network_websocket_end(raced_websockets[i], 1000, "");
    else if (index % 3 == 1) send_text(raced_handles[i], "hello");
    else network_api->websocket_close(raced_handles[i]);
    return true;
}

// Each is freed once, with every message it held, after both have let it go, whichever is first. The messages are counted
// one WebSocket at a time alone, since each thread that runs a job's items keeps blocks of its own.
TEST_CHILD(frees_each_websocket_once) {
    test_compose_counting_core();
    cog_network_hooks = test_hooks;
    core_api->set_log_level(COG_LOG_FATAL); // the ends, and the sends on what is stale
    network_api->websocket_close(open_plain()); // the table's first slots
    cog_network_websocket_end(handed_websocket, 1000, "");
    int64_t before = test_allocations_count_live();

    for (int ends_first = 0; ends_first < 2; ends_first++) {
        cog_websocket websocket = open_plain();
        cog_network_websocket_set_open(handed_websocket);
        add_text("read");
        add_text("waiting");
        cog_network_websocket_add_received(handed_websocket, "half", 4, true, false);
        CHECK(receives(websocket, "read", true));
        send_text(websocket, "taken");
        send_text(websocket, "unsent");
        CHECK_EQ_INT(before + 6, test_allocations_count_live()); // the WebSocket and its five messages
        CHECK(takes("taken", true));
        CHECK_EQ_INT(before + 5, test_allocations_count_live());
        if (ends_first) cog_network_websocket_end(handed_websocket, 1000, "");
        network_api->websocket_close(websocket);
        CHECK_EQ_INT(ends_first ? before : before + 5, test_allocations_count_live());
        if (!ends_first) cog_network_websocket_end(handed_websocket, 1000, "");
        CHECK_EQ_INT(before, test_allocations_count_live());
    }

    // The game's next receive lets the last message go, one that gets none too.
    cog_websocket websocket = open_plain();
    add_text("read");
    CHECK(receives(websocket, "read", true));
    CHECK_EQ_INT(before + 2, test_allocations_count_live());
    CHECK(receives_none(websocket));
    CHECK_EQ_INT(before + 1, test_allocations_count_live());
    cog_network_websocket_end(handed_websocket, 1000, "");
    network_api->websocket_close(websocket);

    cog_network_hooks.close_websocket = ignore_close;
    for (int i = 0; i < raced_count; i++) {
        raced_handles[i] = open_plain();
        raced_websockets[i] = handed_websocket;
        cog_network_websocket_set_open(handed_websocket);
    }
    test_allocations.on_free = count_raced_free;
    cog_job job = core_api->job_run(end_send_or_close, nullptr, raced_count * 3, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
    test_allocations.on_free = nullptr;
    // Not once exactly: a message sent may take the place of one freed. The allocator ends a child that frees twice.
    for (int i = 0; i < raced_count; i++) CHECK(raced_frees[i] >= 1);
}

TEST(a_websocket_is_freed_with_its_messages_once_both_its_client_and_the_game_have_let_it_go) {
    struct test_child child;
    SPAWN(frees_each_websocket_once, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

// ---- a client that breaks its own rules

TEST_CHILD(ends_with_a_message_taken) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_network_hooks = test_hooks;
    send_text(open_plain(), "taken");
    cog_network_websocket_take_unsent(handed_websocket);
    cog_network_websocket_end(handed_websocket, 1000, "");
}

TEST_CHILD(mixes_the_pieces_of_two_messages) {
    cog_plugin_register_builtins();
    test_get_apis();
    cog_network_hooks = test_hooks;
    open_plain();
    cog_network_websocket_add_received(handed_websocket, "text", 4, true, false);
    cog_network_websocket_add_received(handed_websocket, "binary", 6, false, true);
}

TEST(a_client_that_ends_with_a_message_taken_or_mixes_two_messages_ends_the_process) {
    struct test_child child;
    SPAWN(ends_with_a_message_taken, &child);
    CHECK(child.exit_code != 0);
    CHECK(strstr(child.output, "network: a client ended a WebSocket before it finished a message it had taken"));
    SPAWN(mixes_the_pieces_of_two_messages, &child);
    CHECK(child.exit_code != 0);
    CHECK(strstr(child.output, "network: a client added a piece of another message before the last of one"));
}
