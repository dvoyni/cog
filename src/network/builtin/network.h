// network's private header: each system's own client, over base's requests and WebSockets (architecture.md, Network;
// base/base.h).

#ifndef COG_NETWORK_H
#define COG_NETWORK_H

#include "network/builtin/base/base.h"

// The system's client, in its own directory, which api.c puts in base's hooks of the same names (base.h, Hooks).
void cog_network_builtin_send_request(cog_network_request *request);
void cog_network_builtin_cancel_request(cog_network_request *request);
void cog_network_builtin_open_websocket(cog_network_websocket *websocket);
void cog_network_builtin_send_websocket(cog_network_websocket *websocket);
void cog_network_builtin_close_websocket(cog_network_websocket *websocket, int code);
#if defined(__wasm__)
size_t cog_network_builtin_count_handed_over_bytes(const cog_network_websocket *websocket);
#endif

#endif // COG_NETWORK_H
