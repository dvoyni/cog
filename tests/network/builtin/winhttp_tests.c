// Windows' WinHTTP (network/builtin/windows/session.h): a WebSocket quiet for longer than WinHTTP's receive timeout,
// 30 s by default. The session's is made short, and cog's requests, which set none of their own, tell by failing that
// it has passed.

#include "cog.h"
#include "test.h"

#if defined(_WIN32)

#include "network/builtin/windows/session.h"
#include "network/server.h"

static bool shorten_receive_timeout(void) {
    DWORD milliseconds = 500;
    return !cog_winhttp_open_session() && WinHttpSetOption(cog_winhttp_session, WINHTTP_OPTION_RECEIVE_TIMEOUT,
                                                           &milliseconds, sizeof milliseconds);
}

// Waits until the timeout has ended two requests with no answer, one after the other, so that whatever was quiet before
// has been for longer. Gives whether that is what ended them.
static bool outlast_receive_timeout(void) {
    for (int i = 0; i < 2; i++) {
        cog_request request =
            send_and_wait((cog_request_desc){.url = format_server_url("http", "/hold/quiet"), .timeout = 1e6f});
        bool is_late = network_api->request_get_state(request) == COG_REQUEST_FAILED &&
                       strstr(warnings.last, "(Windows' error 12002)"); // ERROR_WINHTTP_TIMEOUT
        network_api->request_close(request);
        if (!is_late) return false;
    }
    return true;
}

TEST_WITH_SERVER(a_websocket_quiet_for_longer_than_the_receive_timeout_stays_open) {
    CHECK(shorten_receive_timeout());
    cog_websocket websocket =
        network_api->websocket_open(&(cog_websocket_desc){.url = format_server_url("ws", "/websocket/echo")});
    while (network_api->websocket_get_state(websocket) == COG_WEBSOCKET_CONNECTING)
        if (!platform_api->test_step()) break;
    CHECK(outlast_receive_timeout());
    CHECK_EQ_INT(COG_WEBSOCKET_OPEN, network_api->websocket_get_state(websocket));
    CHECK(network_api->websocket_send(websocket, (cog_bytes){"still here", 10}, true));
    cog_websocket_message message;
    CHECK(wait_for_message(websocket, &message));
    CHECK(message.data.size == 10 && memcmp(message.data.ptr, "still here", 10) == 0);
    network_api->websocket_close(websocket);
}

// ---- whether WinHTTP holds a WebSocket to the timeout, which Microsoft does not say: found out on one whose limits
// are left as they are, and printed, since cog's stays open either way

static struct {
    DWORD step;  // atomic: the last that ends a call, 0 for none since it was cleared
    DWORD error; // of WINHTTP_CALLBACK_STATUS_REQUEST_ERROR
} told;

static void CALLBACK keep_step(HINTERNET, DWORD_PTR, DWORD step, void *information, DWORD) {
    if (step == WINHTTP_CALLBACK_STATUS_HANDLE_CREATED || step == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) return;
    if (step == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR)
        told.error = ((const WINHTTP_ASYNC_RESULT *)information)->dwError;
    __atomic_store_n(&told.step, step, __ATOMIC_RELEASE);
}

// Waits for a call that has_begun to end, and gives whether it did with step.
static bool wait_for_step(bool has_begun, DWORD step) {
    DWORD last = 0;
    while (has_begun && !(last = __atomic_exchange_n(&told.step, 0, __ATOMIC_ACQ_REL)))
        if (!platform_api->test_step()) break;
    return last == step;
}

// A WebSocket's handle, held to the session's timeout, or NULL with why in told.error.
static HINTERNET open_socket(void) {
    HINTERNET connection;
    HINTERNET request = cog_winhttp_open_handle(format_server_url("http", "/websocket/echo"), "GET", 30, &connection,
                                                &told.error);
    if (!request || !WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) ||
        !cog_winhttp_set_callback(request, keep_step, &told) ||
        !wait_for_step(WinHttpSendRequest(request, nullptr, 0, nullptr, 0, 0, (DWORD_PTR)&told),
                       WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE) ||
        !wait_for_step(WinHttpReceiveResponse(request, nullptr), WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE))
        return nullptr;
    return WinHttpWebSocketCompleteUpgrade(request, (DWORD_PTR)&told);
}

CHILD_WITH_SERVER(finds_out_whether_the_receive_timeout_holds) {
    CHECK(shorten_receive_timeout());
    HINTERNET socket;
    // On a busy machine the handshake itself may take longer than the timeout.
    do {
        told.error = 0;
        socket = open_socket();
    } while (!socket && told.error == ERROR_WINHTTP_TIMEOUT);
    CHECK(socket);
    static char bytes[16]; // which the receive may still fill as the child ends
    DWORD size;
    WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
    CHECK_EQ_INT(0, WinHttpWebSocketReceive(socket, bytes, sizeof bytes, &size, &type));
    CHECK(outlast_receive_timeout());
    DWORD step = __atomic_load_n(&told.step, __ATOMIC_ACQUIRE);
    if (step == WINHTTP_CALLBACK_STATUS_REQUEST_ERROR && told.error == ERROR_WINHTTP_TIMEOUT)
        printf("WinHTTP's receive timeout holds after the upgrade");
    else if (!step) printf("WinHTTP's receive timeout does not hold after the upgrade");
    else printf("the quiet WebSocket ended by step %#lx, error %lu", step, told.error);
}

TEST(whether_winhttp_holds_a_websocket_to_its_receive_timeout_is_found_out) {
    REQUIRE_SERVER();
    struct test_child child;
    SPAWN(finds_out_whether_the_receive_timeout_holds, &child);
    printf("%s\n", child.output);
    CHECK_EQ_INT(0, child.exit_code);
    CHECK(strncmp(child.output, "WinHTTP's receive timeout ", 26) == 0);
}

#endif
