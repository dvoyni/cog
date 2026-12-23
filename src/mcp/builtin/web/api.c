// The web, whose pages cannot listen: a game registers MCP and its tools there as elsewhere, and none is ever called
// (architecture.md, MCP: Phones and the web).

#include "mcp/builtin/mcp.h"

static void start(void *) {
    cog_mcp_end_registering();
}

static const cog_plugin_lifetime lifetime = {.init = start};

void cog_mcp_builtin_register(uint16_t, const char *name, const char *) {
    if (!name || !*name) {
        core_api->fail_at_call(__func__, "name is %s", name ? "empty" : "NULL");
        return;
    }
    core_api->log(COG_LOG_WARN, "mcp: a web page cannot listen, so no agent can attach to the game on the web");
    static bool is_registered;
    if (is_registered) return;
    is_registered = true;
    cog_mcp_register_api();
    cog_plugin_register_lifetime(&lifetime, nullptr);
}
