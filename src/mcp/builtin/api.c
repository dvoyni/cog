// mcp's register function, what the game gives it, and its lifetime (architecture.md, MCP; api.md, mcp).

#include "mcp/builtin/mcp.h"

#include <string.h>

cog_mcp_registration cog_mcp_registered;

// What an agent is told of any game, before the game's own instructions.
static const char own_instructions[] =
    "This is a game that is running now. Its tools look at it and play it, each answering what it did or saw.\n"
    "\"update\" in an answer is how many updates the game has run: two answers with one number describe one moment.\n"
    "The game moves on between two calls. Where it has tools to pause and step it, pause it first; then look, act and "
    "step, and look again.\n";

// The two texts one after the other, from core_api->alloc.
static char *join_texts(const char *first, const char *second) {
    size_t first_size = strlen(first), second_size = strlen(second) + 1;
    char *joined = core_api->alloc(first_size + second_size);
    memcpy(joined, first, first_size);
    memcpy(joined + first_size, second, second_size);
    return joined;
}

static void start(void *) {
    cog_mcp_end_registering();
}

static void run_frame(void *) {
    cog_mcp_server_run_frame();
}

static void run_calls(void *, uint64_t updates) {
    cog_mcp_calls_run(updates);
    cog_mcp_server_send_call_answers();
}

// iOS takes a listening socket away from an app it suspends, so the next frame, once it is back, listens anew.
static void suspend(void *) {
    cog_mcp_server_stop_listening();
}

static void shut_down(void *) {
    cog_mcp_server_close();
}

static const cog_plugin_lifetime lifetime = {
    .init = start, .frame = run_frame, .between_updates = run_calls, .suspend = suspend, .shutdown = shut_down};

void cog_mcp_builtin_register(uint16_t port, const char *name, const char *instructions) {
    if (!name || !*name) {
        core_api->fail_at_call(__func__, "name is %s", name ? "empty" : "NULL");
        return;
    }
    cog_mcp_registration earlier = cog_mcp_registered;
    cog_mcp_registered = (cog_mcp_registration){
        .port = port ? port : 7654,
        .name = cog_mcp_copy_text(name),
        .instructions = join_texts(own_instructions, instructions ? instructions : ""),
    };
    core_api->free(earlier.name);
    core_api->free(earlier.instructions);
    if (earlier.name) return;
    cog_mcp_register_api();
    cog_plugin_register_lifetime(&lifetime, nullptr);
}
