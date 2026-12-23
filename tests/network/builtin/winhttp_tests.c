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

#endif
