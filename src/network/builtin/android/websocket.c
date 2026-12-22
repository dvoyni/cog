// Android's client's WebSockets (network.h), not written yet: each is CLOSED at once, saying so.

#include "network/builtin/network.h"

void cog_network_builtin_open_websocket(cog_network_websocket *websocket) {
    cog_network_websocket_end(websocket, 1006, "cog opens none on Android yet");
}

void cog_network_builtin_send_websocket(cog_network_websocket *) {}

void cog_network_builtin_close_websocket(cog_network_websocket *, int) {}
