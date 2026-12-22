// Headless network's register function, the hooks of base's it fills, and the api and the lifetime it registers:
// builtin's refusals and handles, sending nothing (architecture.md, Headless network and Plugins; api.md, network).

#include "network/builtin/base/base.h"

// Nothing is sent, so there is nothing to stop: the next frame fails what is in flight, and closes every WebSocket.
static void ignore_request(cog_network_request *) {}
static void ignore_websocket(cog_network_websocket *) {}
static void ignore_websocket_close(cog_network_websocket *, int) {}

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

// cog's headless network, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    cog_network_hooks = (cog_network_base_hooks){
        .send_request = ignore_request,
        .cancel_request = ignore_request,
        .open_websocket = ignore_websocket,
        .send_websocket = ignore_websocket,
        .close_websocket = ignore_websocket_close,
    };
    *out_version = COG_NETWORK_API_VERSION;
    return (void *)&api;
}

static void run_frame(void *) {
    cog_network_fail_requests_in_flight();
    cog_network_drop_live_websockets();
}

static const cog_plugin_lifetime lifetime = {.frame = run_frame};

void cog_network_headless_register(void) {
    cog_api_register(COG_NETWORK_API, construct_api, nullptr);
    cog_plugin_register_lifetime(&lifetime, nullptr);
}
