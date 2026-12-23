// The web, whose pages cannot listen: registering MCP there does nothing (architecture.md, MCP: Phones and the web).

#include "cog.h"
#include "core/api.h"

void cog_mcp_builtin_register(uint16_t, const char *, const char *) {
    core_api->log(COG_LOG_WARN, "mcp: a web page cannot listen, so no agent can attach to the game on the web");
}
