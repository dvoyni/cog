// The web's WebSockets (network.h), each the browser's own, which cog.js's websocket.js opens on the page's own thread.
// What happens to one comes through the exports below as the browser has control, while the page is hidden and the
// game's updates stand still too.

#include "network/builtin/network.h"

// cog.js's: opens websocket, of which no message larger than max_unread is taken; timeout is in seconds. Tells what
// happens to it through the exports, and may end it before this returns.
[[clang::import_module("cog"), clang::import_name("network_websocket_open")]] void
cog_web_network_websocket_open(cog_network_websocket *websocket, const char *url, double timeout, size_t max_unread);

// cog.js's: hands the browser a message, copied at the call, to send at once, or as websocket opens.
[[clang::import_module("cog"), clang::import_name("network_websocket_send")]] void
cog_web_network_websocket_send(cog_network_websocket *websocket, const void *bytes, size_t size, bool is_text);

// cog.js's: closes websocket with 1000 once what the browser was handed has gone out, and says nothing more of it;
// false where it is ending it already.
[[clang::import_module("cog"), clang::import_name("network_websocket_close")]] bool
cog_web_network_websocket_close(cog_network_websocket *websocket);

// cog.js's: the bytes the browser was handed and has not sent, its bufferedAmount.
[[clang::import_module("cog"), clang::import_name("network_websocket_count_unsent")]] size_t
cog_web_network_websocket_count_unsent(const cog_network_websocket *websocket);

static void hand_over_unsent(cog_network_websocket *websocket) {
    for (cog_network_message *message; (message = cog_network_websocket_take_unsent(websocket));) {
        cog_web_network_websocket_send(websocket, message->bytes, message->size, message->is_text);
        cog_network_websocket_finish_unsent(websocket, message);
    }
}

// ---- what cog.js tells

[[clang::export_name("cog_web_network_websocket_set_open")]] void
cog_web_network_websocket_set_open(cog_network_websocket *websocket) {
    cog_network_websocket_set_open(websocket);
    hand_over_unsent(websocket);
}

// A whole message, size bytes from cog_web_network_alloc; false once cog.js is to take no more, and to end websocket.
[[clang::export_name("cog_web_network_websocket_add_received")]] bool
cog_web_network_websocket_add_received(cog_network_websocket *websocket, void *bytes, size_t size, bool is_text) {
    bool is_taken = cog_network_websocket_add_received(websocket, bytes, size, is_text, true);
    core_api->free(bytes);
    return is_taken;
}

// The reason is length bytes of UTF-8, from cog_web_network_alloc.
[[clang::export_name("cog_web_network_websocket_end")]] void
cog_web_network_websocket_end(cog_network_websocket *websocket, int code, char *reason, size_t length) {
    cog_network_websocket_end(websocket, code, "%.*s", (int)length, reason);
    core_api->free(reason);
}

// ---- the hooks

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    const cog_websocket_desc *desc = &websocket->desc;
    cog_web_network_websocket_open(websocket, desc->url, desc->timeout, desc->max_unread);
}

void cog_network_builtin_send_websocket(cog_network_websocket *websocket) {
    hand_over_unsent(websocket);
}

// The code is 1000, the only one base has on the web.
void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code) {
    hand_over_unsent(websocket);
    // Ended at once: the browser sends what is left and waits for the server's answer without it, after a quit too. The
    // game may close one from its log's callback, as the reason that it ended is logged.
    if (cog_web_network_websocket_close(websocket)) cog_network_websocket_end(websocket, code, "closed");
}

size_t cog_network_builtin_count_handed_over_bytes(const cog_network_websocket *websocket) {
    return cog_web_network_websocket_count_unsent(websocket);
}
