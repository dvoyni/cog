// The web's client's WebSockets (network.h), not written yet: each is CLOSED at once, saying so.

#include "network/builtin/network.h"

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    cog_network_websocket_end(websocket, 1006, "cog opens none on the web yet");
}

void cog_network_builtin_send_websocket(cog_network_websocket *) {}

void cog_network_builtin_close_websocket(cog_network_websocket *, int) {}

size_t cog_network_builtin_count_handed_over_bytes(const cog_network_websocket *) {
    return 0;
}
