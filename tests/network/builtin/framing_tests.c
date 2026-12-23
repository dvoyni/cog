// base's framing (network/builtin/base/base.h), the WebSocket protocol where the system's client has none, with the test
// as the stream and as the server: the handshake and its answer's check, frames cut anywhere, masks, what a server may
// not send, what goes out as either side closes, and how long a close is waited for, in a time of the test's own.

#include "cog.h"
#include "test.h"

#if defined(__linux__)

#include "allocations.h"
#include "network/builtin/base/base.h"

#include <string.h>

// ---- the test's client: one WebSocket at a time, its stream these calls

static cog_network_base_hooks kept_hooks;
static cog_websocket websocket;
static cog_network_websocket *framing_websocket;
static cog_network_framing *framing;
static char logged[512]; // the last line at COG_LOG_WARN or above

static void make_framing(cog_network_websocket *handed) {
    framing_websocket = handed;
    framing = cog_network_framing_make(handed);
}

static void ignore_send(cog_network_websocket *) {}

static void close_framing(cog_network_websocket *, int code) {
    cog_network_framing_close(framing, code);
}

static void keep_log(void *, cog_log_level level, const char *message) {
    if (level >= COG_LOG_WARN) snprintf(logged, sizeof logged, "%s", message);
}

static void restore_hooks(void) {
    cog_network_hooks = kept_hooks;
}

static void use_framing(void) {
    kept_hooks = cog_network_hooks;
    test_at_end(restore_hooks);
    cog_network_hooks = (cog_network_base_hooks){
        .open_websocket = make_framing, .send_websocket = ignore_send, .close_websocket = close_framing};
    core_api->on_log(keep_log, nullptr);
    logged[0] = 0;
}

static unsigned char written[200000]; // what write_all wrote, written_size bytes and an end
static size_t written_size;

// Writes all there is to write, a part of what the framing gives at a time.
static void write_all(void) {
    written_size = 0;
    for (cog_bytes output; (output = cog_network_framing_get_output(framing)).size;) {
        size_t size = output.size < 1000 ? output.size : 1000;
        CHECK(written_size + size < sizeof written);
        memcpy(written + written_size, output.ptr, size);
        written_size += size;
        cog_network_framing_advance_output(framing, size);
    }
    written[written_size] = 0;
}

static void receive_text(const char *text) {
    cog_network_framing_receive(framing, text, strlen(text));
}

// Has the server send the bytes of a string literal, its end left out.
#define RECEIVE(literal) cog_network_framing_receive(framing, (literal), sizeof(literal) - 1)

static char accept_line[64]; // the Sec-WebSocket-Accept that answers the last request

// Opens a WebSocket, and writes its handshake's request.
static void open_connecting(const char *url) {
    websocket = network_api->websocket_open(&(cog_websocket_desc){.url = url, .timeout = 10});
    write_all();
    const char *key = strstr((const char *)written, "\r\nSec-WebSocket-Key: ");
    CHECK(key != nullptr);
    char accept[29];
    cog_network_make_accept(key + 21, accept);
    snprintf(accept_line, sizeof accept_line, "Sec-WebSocket-Accept: %s\r\n", accept);
}

static void open_whole(void) {
    open_connecting("ws://game.example/play");
    receive_text("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n");
    receive_text(accept_line);
    receive_text("\r\n");
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
}

// Ends it, as the client does once the stream has ended or there is no time left, and checks the code and the log's
// reason.
static void end_with(int code, const char *reason) {
    cog_network_framing_end(framing, "the stream ended");
    CHECK_EQ_INT(COG_WEBSOCKET_CLOSED, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(code, network_api->websocket_get_close_code(websocket));
    char expected[256];
    snprintf(expected, sizeof expected, "network: WebSocket ws://game.example/play closed with %d%s%s", code,
             *reason ? ": " : "", reason);
    CHECK_EQ_STR(expected, logged);
    network_api->websocket_close(websocket);
}

static void check_received(const char *text, bool is_text) {
    cog_websocket_message message;
    CHECK(network_api->websocket_receive(websocket, &message));
    CHECK_EQ_INT(is_text, message.is_text);
    CHECK_EQ_UINT(strlen(text), message.data.size);
    CHECK(memcmp(text, message.data.ptr, message.data.size) == 0);
}

static bool send_text(const char *text) {
    return network_api->websocket_send(websocket, (cog_bytes){text, strlen(text)}, true);
}

// Reads the frame at *cursor, of what was written, and moves *cursor past it: its first byte, its mask, and its payload,
// unmasked where it is.
static void read_frame(unsigned char **cursor, unsigned char *out_first, unsigned char out_mask[4],
                       cog_bytes *out_payload) {
    unsigned char *at = *cursor;
    *out_first = at[0];
    CHECK(at[1] & 0x80); // masked
    size_t size = at[1] & 0x7f;
    int length_size = size == 126 ? 2 : size == 127 ? 8 : 0;
    if (length_size) size = 0;
    for (int i = 0; i < length_size; i++) size = size << 8 | at[2 + i];
    at += 2 + length_size;
    memcpy(out_mask, at, 4);
    at += 4;
    for (size_t i = 0; i < size; i++) at[i] ^= out_mask[i % 4];
    *out_payload = (cog_bytes){at, size};
    *cursor = at + size;
}

// Whether what is written next is one frame alone, starting with first, whose payload is that literal's bytes.
#define WRITES(first, literal) writes_frame((first), (literal), sizeof(literal) - 1)

static bool writes_frame(unsigned char first, const char *payload, size_t size) {
    write_all();
    if (!written_size) return false;
    unsigned char *at = written, first_written = 0, mask[4];
    cog_bytes payload_written = {};
    read_frame(&at, &first_written, mask, &payload_written);
    return at == written + written_size && first_written == first && payload_written.size == size &&
           memcmp(payload_written.ptr, payload, size) == 0;
}

// ---- the handshake

// RFC 6455's own example, section 1.3.
TEST(a_key_makes_the_accept_the_protocol_has_for_it) {
    char accept[29];
    cog_network_make_accept("dGhlIHNhbXBsZSBub25jZQ==", accept);
    CHECK_EQ_STR("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", accept);
}

TEST(the_handshakes_request_names_the_path_and_the_host_with_a_key_of_its_own) {
    use_framing();
    static const char *const urls[] = {"ws://game.example/play?token=1", "wss://[::1]:8080", "ws://game.example?a=/b"};
    static const char *const starts[] = {"GET /play?token=1 HTTP/1.1\r\nHost: game.example\r\n",
                                         "GET / HTTP/1.1\r\nHost: [::1]:8080\r\n",
                                         "GET /?a=/b HTTP/1.1\r\nHost: game.example\r\n"};
    char keys[3][25];
    for (int i = 0; i < 3; i++) {
        open_connecting(urls[i]);
        const char *request = (const char *)written;
        CHECK(strncmp(starts[i], request, strlen(starts[i])) == 0);
        CHECK(strstr(request, "\r\nUpgrade: websocket\r\n"));
        CHECK(strstr(request, "\r\nConnection: Upgrade\r\n"));
        CHECK(strstr(request, "\r\nSec-WebSocket-Version: 13\r\n"));
        const char *key = strstr(request, "\r\nSec-WebSocket-Key: ");
        CHECK(key != nullptr);
        snprintf(keys[i], sizeof keys[i], "%s", key + 21);
        CHECK_EQ_UINT(24, strcspn(key + 21, "\r"));
        CHECK_EQ_STR("\r\n\r\n", request + written_size - 4);
        cog_network_framing_end(framing, "");
        network_api->websocket_close(websocket);
    }
    CHECK(strcmp(keys[0], keys[1]) != 0 && strcmp(keys[1], keys[2]) != 0);
}

TEST(an_answer_opens_it_however_it_is_written_and_cut_with_frames_right_after_it) {
    use_framing();
    open_connecting("ws://game.example/play");
    char answer[2048], long_value[1000];
    memset(long_value, 'x', sizeof long_value);
    int length = snprintf(answer, sizeof answer,
                          "HTTP/1.1 101\r\nserver: %.1000s\r\nUPGRADE: h2c , WebSocket\r\nconnection:keep-alive, upgrade\t\r\n"
                          "Sec-WebSocket-Protocol:\r\n%s\r\n\x81\x02hi", long_value, accept_line);
    for (int i = 0; i < length; i++) cog_network_framing_receive(framing, answer + i, 1);
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    check_received("hi", true);
    CHECK_EQ_INT(-1, cog_network_framing_get_milliseconds_left(framing));
    end_with(1006, "the stream ended");
}

// Answers the handshake with status_line and headers, with the right accept where has_accept, which does not open it.
static void check_refused(const char *status_line, const char *headers, bool has_accept, const char *reason) {
    open_connecting("ws://game.example/play");
    receive_text(status_line);
    receive_text(headers);
    if (has_accept) receive_text(accept_line);
    receive_text("\r\n");
    CHECK_EQ_INT(COG_WEBSOCKET_CONNECTING, network_api->websocket_get_state(websocket));
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    CHECK(!cog_network_framing_get_output(framing).size);
    end_with(1006, reason);
}

TEST(an_answer_that_does_not_open_it_ends_it_with_1006_and_why_is_logged) {
    use_framing();
    static const char switching[] = "HTTP/1.1 101 Switching Protocols\r\n";
#define UPGRADES "Upgrade: websocket\r\nConnection: Upgrade\r\n"
#define ANSWER "the server's answer to the handshake "
    check_refused("HTTP/1.1 403 Forbidden\r\n", "", false, "the server answered the handshake with status 403, not 101");
    check_refused("HTTP/1.1 200 OK\r\n", UPGRADES, true, "the server answered the handshake with status 200, not 101");
    check_refused("SSH-2.0-server\r\n", "", false, ANSWER "is not HTTP/1.1's");
    check_refused(switching, "Connection: Upgrade\r\n", true, ANSWER "has no Upgrade: websocket");
    check_refused(switching, "Upgrade: websocket\r\n", true, ANSWER "has no Connection: Upgrade");
    check_refused(switching, UPGRADES, false, ANSWER "has no Sec-WebSocket-Accept of its key's");
    check_refused(switching, UPGRADES "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n", false,
                  ANSWER "has no Sec-WebSocket-Accept of its key's");
    check_refused(switching, UPGRADES "Sec-WebSocket-Extensions: permessage-deflate\r\n", true,
                  ANSWER "names an extension or a subprotocol not asked for");
    check_refused(switching, UPGRADES "Sec-WebSocket-Protocol: chat\r\n", true,
                  ANSWER "names an extension or a subprotocol not asked for");
}

// ---- frames

TEST(each_frame_is_masked_with_a_key_of_its_own) {
    use_framing();
    open_whole();
    for (int i = 0; i < 8; i++) CHECK(send_text("hello"));
    write_all();
    unsigned char masks[8][4], *at = written;
    for (int i = 0; i < 8; i++) {
        unsigned char first;
        cog_bytes payload;
        read_frame(&at, &first, masks[i], &payload);
        CHECK_EQ_INT(0x81, first);
        CHECK(payload.size == 5 && memcmp(payload.ptr, "hello", 5) == 0);
        for (int j = 0; j < i; j++) CHECK(memcmp(masks[i], masks[j], 4) != 0);
    }
    CHECK_EQ_PTR(written + written_size, at);
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    end_with(1006, "the stream ended");
}

// Larger than the framing gives at once, so that its mask goes on across what it gives.
TEST(a_large_message_goes_out_whole_and_is_unsent_until_its_last_byte_is_written) {
    use_framing();
    open_whole();
    static unsigned char sent[100000];
    for (size_t i = 0; i < sizeof sent; i++) sent[i] = (unsigned char)(i * 31 + i / 251);
    CHECK(network_api->websocket_send(websocket, COG_BYTES(sent), false));
    cog_bytes output = cog_network_framing_get_output(framing);
    CHECK(output.size > 0 && output.size < sizeof sent);
    CHECK_EQ_UINT(sizeof sent, network_api->websocket_get_unsent(websocket));
    CHECK(writes_frame(0x82, (const char *)sent, sizeof sent));
    CHECK_EQ_UINT(0, network_api->websocket_get_unsent(websocket));
    end_with(1006, "the stream ended");
}

TEST(frames_cut_anywhere_are_read_the_same) {
    use_framing();
    static const char frames[] = "\x01\x03h\xc3\xa9\x89\x01!\x00\x00\x80\x04 \xe2\x82\xac\x82\x7e\x00\x7e"
                                 "123456789012345678901234567890123456789012345678901234567890123"
                                 "123456789012345678901234567890123456789012345678901234567890123"
                                 "\x81\x7f\x00\x00\x00\x00\x00\x00\x00\x02hi\x82\x00\x8a\x00";
    for (size_t piece = 1; piece < sizeof frames; piece += 3) {
        open_whole();
        for (size_t at = 0; at < sizeof frames - 1; at += piece) {
            size_t left = sizeof frames - 1 - at;
            cog_network_framing_receive(framing, frames + at, left < piece ? left : piece);
        }
        check_received("h\xc3\xa9 \xe2\x82\xac", true);
        check_received("123456789012345678901234567890123456789012345678901234567890123"
                       "123456789012345678901234567890123456789012345678901234567890123", false);
        check_received("hi", true);
        check_received("", false);
        CHECK(WRITES(0x8a, "!"));
        end_with(1006, "the stream ended");
    }
}

TEST(a_pong_goes_out_between_the_messages_and_answers_the_last_ping_alone) {
    use_framing();
    open_whole();
    CHECK(send_text("one"));
    CHECK(send_text("two"));
    CHECK(cog_network_framing_get_output(framing).size > 0);
    RECEIVE("\x89\x01" "a" "\x89\x01" "b");
    write_all();
    static const char *const payloads[] = {"one", "b", "two"};
    unsigned char *at = written, first, mask[4];
    for (int i = 0; i < 3; i++) {
        cog_bytes payload;
        read_frame(&at, &first, mask, &payload);
        CHECK_EQ_INT(i == 1 ? 0x8a : 0x81, first);
        CHECK(payload.size == strlen(payloads[i]) && memcmp(payload.ptr, payloads[i], payload.size) == 0);
    }
    CHECK_EQ_PTR(written + written_size, at);
    end_with(1006, "the stream ended");
}

// Has the server send bytes, which break the protocol: it is told code, once, before what is unsent, and nothing more of
// its is read; the stream is then left for it to end.
static void check_broken(const char *bytes, size_t size, const char *code, const char *reason) {
    open_whole();
    RECEIVE("\x81\x02hi");
    CHECK(send_text("unsent"));
    cog_network_framing_receive(framing, bytes, size);
    RECEIVE("\x81\x04more");
    CHECK(writes_frame(0x88, code, 2));
    CHECK(cog_network_framing_get_milliseconds_left(framing) > 0);
    CHECK(!cog_network_framing_get_output(framing).size);
    check_received("hi", true);
    cog_websocket_message message;
    CHECK(!network_api->websocket_receive(websocket, &message));
    end_with(1006, reason);
}

#define CHECK_BROKEN(literal, code, reason) check_broken((literal), sizeof(literal) - 1, (code), (reason))

TEST(what_a_server_may_not_send_ends_it_with_1006_and_the_server_is_told_why) {
    use_framing();
#define PROTOCOL_ERROR "\x03\xea" // 1002
#define BAD_TEXT "\x03\xef"       // 1007
    CHECK_BROKEN("\xc1\x02hi", PROTOCOL_ERROR, "the server sent a frame with a reserved bit set");
    CHECK_BROKEN("\x81\x82\1\2\3\4hi", PROTOCOL_ERROR, "the server sent a masked frame");
    CHECK_BROKEN("\x83\x00", PROTOCOL_ERROR, "the server sent a frame of no kind there is");
    CHECK_BROKEN("\x8b\x00", PROTOCOL_ERROR, "the server sent a frame of no kind there is");
    CHECK_BROKEN("\x82\x7f\x80\0\0\0\0\0\0\0", PROTOCOL_ERROR, "the server sent a frame of no size there is");
    CHECK_BROKEN("\x09\x00", PROTOCOL_ERROR, "the server sent a control frame that is too large or cut");
    CHECK_BROKEN("\x89\x7e\x00\x7e", PROTOCOL_ERROR, "the server sent a control frame that is too large or cut");
    CHECK_BROKEN("\x80\x02hi", PROTOCOL_ERROR, "the server sent the rest of no message");
    CHECK_BROKEN("\x01\x02hi\x81\x02hi", PROTOCOL_ERROR, "the server sent a message inside another");
    CHECK_BROKEN("\x81\x03hi\xff", BAD_TEXT, "the server sent text that is not UTF-8 at 2");
    CHECK_BROKEN("\x01\x03hi\xc3\x80\x01!", BAD_TEXT, "the server sent text that is not UTF-8 at 2");
    CHECK_BROKEN("\x88\x01\x03", PROTOCOL_ERROR, "the server's close has no code a server may give");
    CHECK_BROKEN("\x88\x02\x03\xed", PROTOCOL_ERROR, "the server's close has no code a server may give"); // 1005
    CHECK_BROKEN("\x88\x03\x03\xe8\xff", BAD_TEXT, "the server's reason to close is not UTF-8");
}

TEST(a_server_that_sends_past_max_unread_is_told_1009_before_what_is_unsent) {
    use_framing();
    open_whole();
    constexpr size_t max_unread = sizeof(cog_network_message) + 4; // the struct of the one that waits
    framing_websocket->desc.max_unread = max_unread;
    CHECK(send_text("unsent"));
    RECEIVE("\x81\x02hi\x01\x01!\x80\x02no\x81\x01?");
    CHECK(cog_network_framing_get_milliseconds_left(framing) > 0);
    CHECK(WRITES(0x88, "\x03\xf1"));
    // Its answer is not read, and the end of the stream is waited for.
    RECEIVE("\x88\x02\x03\xf1");
    CHECK(cog_network_framing_get_milliseconds_left(framing) > 0);
    check_received("hi", true);
    cog_websocket_message message;
    CHECK(!network_api->websocket_receive(websocket, &message));
    char reason[64];
    snprintf(reason, sizeof reason, "more than max_unread, %zu bytes, would wait for the game", max_unread);
    end_with(1006, reason);

    // Messages of no bytes: one waits, and the next meets the limit.
    open_whole();
    framing_websocket->desc.max_unread = 4;
    RECEIVE("\x81\x00\x81\x00");
    CHECK(WRITES(0x88, "\x03\xf1"));
    check_received("", true);
    CHECK(!network_api->websocket_receive(websocket, &message));
    end_with(1006, "more than max_unread, 4 bytes, would wait for the game");
}

// ---- a close

TEST(a_servers_close_is_answered_with_its_code_before_what_is_unsent) {
    use_framing();
    open_whole();
    CHECK(send_text("unsent"));
    RECEIVE("\x81\x02hi\x88\x08\x0f\xa1" "banned" "\x81\x02no");
    CHECK(cog_network_framing_get_milliseconds_left(framing) > 0);
    CHECK(WRITES(0x88, "\x0f\xa1"));
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    check_received("hi", true);
    end_with(4001, "banned");

    // The game's own close does not take the place of either answer.
    open_whole();
    RECEIVE("\x88\x02\x0f\xa1");
    network_api->websocket_close(websocket);
    CHECK(WRITES(0x88, "\x0f\xa1"));
    cog_network_framing_end(framing, "");
    open_whole();
    RECEIVE("\x81\x01\xff");
    network_api->websocket_close(websocket);
    CHECK(WRITES(0x88, "\x03\xef"));
    cog_network_framing_end(framing, "");

    open_whole();
    RECEIVE("\x88\x00");
    CHECK(WRITES(0x88, ""));
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    end_with(1005, "");
}

// The client closes it as a quit does, with the game's handle still there to read what became of it.
TEST(a_close_goes_out_after_what_is_unsent_and_the_servers_answer_ends_it) {
    use_framing();
    open_whole();
    CHECK(send_text("one"));
    cog_network_framing_close(framing, 1001);
    write_all();
    unsigned char *at = written, first, mask[4];
    cog_bytes payload;
    read_frame(&at, &first, mask, &payload);
    CHECK(first == 0x81 && payload.size == 3 && memcmp(payload.ptr, "one", 3) == 0);
    read_frame(&at, &first, mask, &payload);
    CHECK(first == 0x88 && payload.size == 2 && memcmp(payload.ptr, "\x03\xe9", 2) == 0);
    CHECK_EQ_PTR(written + written_size, at);
    // What was on its way still arrives, and nothing follows the close.
    RECEIVE("\x81\x02hi\x89\x00");
    CHECK(!cog_network_framing_get_output(framing).size);
    CHECK(cog_network_framing_get_milliseconds_left(framing) > 0);
    RECEIVE("\x88\x02\x03\xe9");
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    check_received("hi", true);
    end_with(1001, "");
}

// ---- time, which stands still but where the test moves it, and memory

static double now;

static double get_still_time(void) {
    return now;
}

static void *construct_still_core(void *, const void *current, uint32_t *) {
    static cog_core_api still_core;
    still_core = *(const cog_core_api *)current;
    still_core.get_time = get_still_time;
    return &still_core;
}

TEST_CHILD(waits_for_an_opening_and_a_close) {
    cog_plugin_register_builtins();
    cog_api_register(COG_CORE_API, construct_still_core, nullptr);
    test_get_apis();
    use_framing();

    // An opening, for its desc's timeout from the call.
    now = 100;
    open_connecting("ws://game.example/play");
    CHECK_EQ_INT(10000, cog_network_framing_get_milliseconds_left(framing));
    now = 109.5;
    CHECK_EQ_INT(500, cog_network_framing_get_milliseconds_left(framing));
    now = 110;
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    end_with(1006, "it did not open in 10 seconds");

    // A close, for cog_network_close_limit since bytes last went out.
    constexpr int limit = (int)(cog_network_close_limit * 1000);
    open_whole();
    static unsigned char large[20000];
    CHECK(network_api->websocket_send(websocket, COG_BYTES(large), false));
    now = 1000;
    CHECK_EQ_INT(-1, cog_network_framing_get_milliseconds_left(framing));
    cog_network_framing_close(framing, 1001);
    CHECK_EQ_INT(limit, cog_network_framing_get_milliseconds_left(framing));
    now += cog_network_close_limit - 1;
    CHECK_EQ_INT(1000, cog_network_framing_get_milliseconds_left(framing));
    write_all();
    CHECK_EQ_INT(limit, cog_network_framing_get_milliseconds_left(framing));
    now += cog_network_close_limit - 1;
    RECEIVE("\x81\x02hi"); // no close, so nothing waits longer for it
    CHECK_EQ_INT(1000, cog_network_framing_get_milliseconds_left(framing));
    now += 1;
    CHECK_EQ_INT(0, cog_network_framing_get_milliseconds_left(framing));
    end_with(1006, "the server did not answer the close");
}

// Each ends with something half done, and leaves nothing behind.
TEST_CHILD(frees_what_it_holds) {
    test_compose_counting_core();
    use_framing();
    open_whole();
    end_with(1006, "the stream ended"); // the handles' table
    int64_t before = test_allocations_count_live();

    websocket = network_api->websocket_open(&(cog_websocket_desc){.url = "ws://game.example/play"});
    CHECK(send_text("unsent"));
    end_with(1006, "the stream ended"); // its request not written
    CHECK_EQ_INT(before, test_allocations_count_live());

    open_whole();
    CHECK(send_text("half"));
    CHECK(send_text("unsent"));
    CHECK(cog_network_framing_get_output(framing).size > 0);
    cog_network_framing_advance_output(framing, 3);
    RECEIVE("\x81\x02hi\x01\x05ha");
    end_with(1006, "the stream ended");
    CHECK_EQ_INT(before, test_allocations_count_live());
}

static void check_child(const struct test_child *child) {
    CHECK_EQ_STR("", child->output);
    CHECK_EQ_INT(0, child->exit_code);
}

TEST(an_opening_ends_at_its_timeout_and_a_close_once_nothing_has_gone_out_for_a_while) {
    struct test_child child;
    SPAWN(waits_for_an_opening_and_a_close, &child);
    check_child(&child);
}

TEST(a_framing_frees_its_request_and_the_message_it_was_sending) {
    struct test_child child;
    SPAWN(frees_what_it_holds, &child);
    check_child(&child);
}

#endif
