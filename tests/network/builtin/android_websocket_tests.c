// Android's WebSockets over Java's sockets (network/builtin/android/websocket.c): their TLS, whose certificate is to be
// trusted and of the host's name; one the system cuts while the app is in the background; one whose server takes
// nothing more; an exit with some live; and a process with no Java VM. The rest is every system's, in
// websocket_tests.c.

#include "network/server.h"

#if defined(__ANDROID__)

#include "network/builtin/base/base.h"
#include "network/trust_server.h"

static cog_websocket open_at(const char *scheme, const char *path) {
    return network_api->websocket_open(&(cog_websocket_desc){.url = format_server_url(scheme, path)});
}

static void wait_until_open(cog_websocket websocket) {
    while (network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CONNECTING)
        if (!platform_api->test_step()) break;
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
}

// Waits until websocket is CLOSED, dropped or never open.
static void check_dropped(cog_websocket websocket) {
    cog_websocket_message message;
    CHECK(!wait_for_message(websocket, &message));
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(websocket));
    CHECK_EQ_INT(1, warnings.count);
    network_api->websocket_close(websocket);
}

// ---- TLS

// Larger than the buffers between the two hold, so that each side reads while it writes.
TEST_WITH_SERVER(large_messages_go_both_ways_at_once_over_tls_on_android) {
    static unsigned char bytes[8 * 1024 * 1024];
    for (size_t i = 0; i < sizeof bytes; i++) bytes[i] = (unsigned char)(i * 31 + i / 251);
    trust_server();
    cog_websocket websocket = open_at("wss", "/websocket/echo");
    for (int i = 0; i < 2; i++) CHECK(network_api->websocket_send(websocket, COG_BYTES(bytes), false));
    for (int i = 0; i < 2; i++) {
        cog_websocket_message message;
        CHECK(wait_for_message(websocket, &message));
        CHECK_EQ_UINT(sizeof bytes, message.data.size);
        CHECK(memcmp(bytes, message.data.ptr, sizeof bytes) == 0);
    }
    network_api->websocket_close(websocket);
    CHECK_EQ_STR("", warnings.last);
}

TEST_WITH_SERVER(a_certificate_no_one_trusts_opens_no_websocket_on_android) {
    check_dropped(open_at("wss", "/websocket/echo"));
    CHECK(strstr(warnings.last, "Trust anchor for certification path not found"));
}

// GitHub asked for by its address, which its certificate does not name.
TEST_WITH_SERVER(a_certificate_of_another_name_opens_no_websocket_on_android) {
    const char *address = find_github();
    if (!*address) return;
    char url[128];
    snprintf(url, sizeof url, "wss://%s/", address);
    check_dropped(network_api->websocket_open(&(cog_websocket_desc){.url = url}));
    CHECK(strstr(warnings.last, "No subjectAltNames on the certificate match"));
}

// GitHub opens no WebSocket there, so what it answers came through a TLS whose certificate the system trusts.
TEST_WITH_SERVER(a_good_certificate_is_taken_for_a_websocket_on_android) {
    if (!*find_github()) return;
    check_dropped(network_api->websocket_open(&(cog_websocket_desc){.url = "wss://api.github.com/"}));
    CHECK(strstr(warnings.last, "closed with 1006: the server answered the handshake with status "));
}

// ---- the end

TEST_WITH_SERVER(a_websocket_cut_while_the_app_is_suspended_reads_closed_after_the_resume_on_android) {
    cog_websocket websocket = open_at("ws", "/websocket/drop-released/background");
    wait_until_open(websocket);
    platform_api->test_app_suspend();
    platform_api->test_step();
    check_text(200, "released", get_from_server("/release/background"));
    platform_api->test_app_resume();
    check_dropped(websocket);
}

// Java holds the writer in a write then, which only the plain socket's closing ends, once cog_network_close_limit has
// passed.
TEST_WITH_SERVER(a_closed_websocket_whose_server_takes_nothing_more_ends_on_android) {
    trust_server();
    static unsigned char bytes[8 * 1024 * 1024];
    static const char *const schemes[] = {"ws", "wss"};
    cog_websocket websockets[2];
    for (int i = 0; i < 2; i++) {
        websockets[i] = open_at(schemes[i], "/websocket/hold/never");
        wait_until_open(websockets[i]);
        while (network_api->websocket_send(websockets[i], COG_BYTES(bytes), false)) {}
    }
    for (int i = 0; i < 2; i++) network_api->websocket_close(websockets[i]);
    CHECK(cog_network_is_closing_websockets());
    while (cog_network_is_closing_websockets())
        if (!platform_api->test_step()) break;
    CHECK_EQ_INT(0, warnings.count);
}

// Some connecting, some shaking hands and some open, as the exit comes.
TEST_CHILD(exits_with_websockets_live_on_android) {
    compose_with_server();
    core_api->set_log_level(COG_LOG_FATAL); // the certificate is refused
    static const char *const paths[] = {"/websocket/echo", "/hold/exit"};
    cog_websocket first = {};
    for (int i = 0; i < 32; i++) {
        cog_websocket websocket = open_at(i % 3 == 2 ? "wss" : "ws", paths[i % 2]);
        network_api->websocket_send(websocket, (cog_bytes){"hello", 5}, true);
        if (i % 4 == 3) network_api->websocket_close(websocket);
        if (i == 0) first = websocket;
    }
    while (network_api->websocket_get_state(first) == COG_WEBSOCKET_CONNECTING) {}
}

TEST(a_process_exits_with_websockets_live_on_android) {
    RUN_CHILD_WITH_SERVER(exits_with_websockets_live_on_android);
}

// ---- no Java VM

TEST_CHILD(opens_without_a_java_vm) {
    cog_core_builtin_register();
    cog_network_builtin_register();
    test_get_apis();
    cog_websocket websocket = network_api->websocket_open(&(cog_websocket_desc){.url = "ws://127.0.0.1:1/"});
    while (network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CONNECTING) {}
    CHECK_EQ_INT(1006, network_api->websocket_get_close_code(websocket));
    network_api->websocket_close(websocket);
}

TEST(a_websocket_closes_in_a_process_with_no_java_vm_and_says_why) {
    struct test_child child;
    SPAWN(opens_without_a_java_vm, &child);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strstr(child.output, "WebSocket ws://127.0.0.1:1/ closed with 1006: the process has no Java VM"));
}

#endif
