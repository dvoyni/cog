// mcp's register function, what the game gives it, and its lifetime (architecture.md, MCP; api.md, mcp).

#include "mcp/builtin/mcp.h"

#include <string.h>

cog_mcp_registration cog_mcp_registered;

static char *copy_text(const char *text) {
    if (!text) return nullptr;
    size_t size = strlen(text) + 1;
    return memcpy(core_api->alloc(size), text, size);
}

static void run_frame(void *) {
    cog_mcp_server_run_frame();
}

// iOS takes a listening socket away from an app it suspends, so the next frame, once it is back, listens anew.
static void suspend(void *) {
    cog_mcp_server_stop_listening();
}

static void shut_down(void *) {
    cog_mcp_server_close();
}

static const cog_plugin_lifetime lifetime = {.frame = run_frame, .suspend = suspend, .shutdown = shut_down};

void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions) {
    if (!name || !*name) {
        core_api->fail_at_call(__func__, "name is %s", name ? "empty" : "NULL");
        return;
    }
    cog_mcp_registration earlier = cog_mcp_registered;
    cog_mcp_registered = (cog_mcp_registration){
        .port = port ? port : 7654, .name = copy_text(name), .instructions = copy_text(instructions)};
    core_api->free(earlier.name);
    core_api->free(earlier.instructions);
    if (!earlier.name) cog_plugin_register_lifetime(&lifetime, nullptr);
}
