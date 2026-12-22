// Headless network's register function, the hooks of base's it fills, and the api and the lifetime it registers:
// builtin's refusals and handles, sending nothing (architecture.md, Headless network and Plugins; api.md, network).

#include "network/builtin/base/base.h"

// Nothing is sent, so there is nothing to stop: the next frame fails what is in flight.
static void ignore_request(cog_network_request *) {}

static const cog_network_api api = {
    .request_send = network_request_send,
    .request_get_state = network_request_get_state,
    .request_get_status = network_request_get_status,
    .request_get_body = network_request_get_body,
    .request_close = network_request_close,
};

// cog's headless network, in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    cog_network_hooks = (cog_network_base_hooks){.send_request = ignore_request, .cancel_request = ignore_request};
    *out_version = COG_NETWORK_API_VERSION;
    return (void *)&api;
}

static void run_frame(void *) {
    cog_network_fail_requests_in_flight();
}

static const cog_plugin_lifetime lifetime = {.frame = run_frame};

void cog_network_headless_register(void) {
    cog_api_register(COG_NETWORK_API, construct_api, nullptr);
    cog_plugin_register_lifetime(&lifetime, nullptr);
}
