// network's private header: each system's own client, over base's requests (architecture.md, Network; base/base.h).

#ifndef COG_NETWORK_H
#define COG_NETWORK_H

#include "network/builtin/base/base.h"

// The system's client, in its own directory, which api.c puts in base's hooks of the same names (base.h, Hooks).
void cog_network_builtin_send_request(cog_network_request *request);
void cog_network_builtin_cancel_request(cog_network_request *request);

#endif // COG_NETWORK_H
