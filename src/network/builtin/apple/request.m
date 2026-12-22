// Apple's systems' client (network.h), not written yet: each request fails at once, saying so.

#include "network/builtin/network.h"

void cog_network_builtin_send_request(cog_network_request *request) {
    cog_network_request_fail(request, "cog sends nothing on Apple's systems yet");
}

void cog_network_builtin_cancel_request(cog_network_request *) {}
