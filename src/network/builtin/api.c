// network's register function, the hooks of base's it fills, and the api and the lifetime it registers (architecture.md,
// Quitting and suspending, Headless and Plugins; api.md, network).

#include "network/builtin/network.h"

static const cog_network_api api = {
    .request_send = network_request_send,
    .request_get_state = network_request_get_state,
    .request_get_status = network_request_get_status,
    .request_get_body = network_request_get_body,
    .request_close = network_request_close,
    .websocket_open = network_websocket_open,
    .websocket_get_state = network_websocket_get_state,
    .websocket_receive = network_websocket_receive,
    .websocket_send = network_websocket_send,
    .websocket_get_unsent = network_websocket_get_unsent,
    .websocket_get_close_code = network_websocket_get_close_code,
    .websocket_close = network_websocket_close,
};

// cog's network, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    cog_network_hooks = (cog_network_base_hooks){
        .send_request = cog_network_builtin_send_request,
        .cancel_request = cog_network_builtin_cancel_request,
        .open_websocket = cog_network_builtin_open_websocket,
        .send_websocket = cog_network_builtin_send_websocket,
        .close_websocket = cog_network_builtin_close_websocket,
#if defined(__wasm__)
        .count_handed_over_bytes = cog_network_builtin_count_handed_over_bytes, // the browser's own count
#endif
    };
    *out_version = COG_NETWORK_API_VERSION;
    return (void *)&api;
}

// The most seconds a suspend waits: Android's onStop has 4 in all, and iOS gives about 5.
constexpr double most_suspend_wait = 4;

static void suspend(void *) {
    cog_network_wait_at_suspend(most_suspend_wait);
}

static void shut_down(void *) {
    cog_network_wait_at_quit();
}

static const cog_plugin_lifetime lifetime = {.suspend = suspend, .shutdown = shut_down};

void cog_network_builtin_register(void) {
    cog_api_register(COG_NETWORK_API, construct_api, nullptr);
    cog_plugin_register_lifetime(&lifetime, nullptr);
}
