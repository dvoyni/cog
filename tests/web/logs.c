// The web's smoke run: core_api->log at every level below COG_LOG_FATAL, from COG_LOG_TRACE up, then, once memory has grown
// under cog.js's view of it, from COG_LOG_WARN up, which leaves out the version cog_run logs. Its first update quits.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition

// More than wasm memory starts with, so allocating it grows memory.
constexpr size_t growth_size = 64u << 20;

static void log_each_level(const char *pass) {
    for (cog_log_level level = COG_LOG_TRACE; level < COG_LOG_FATAL; level++)
        core_api->log(level, "%s %d", pass, (int)level);
}

static void update(void *) {
    platform_api->quit();
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    core_api->set_log_level(COG_LOG_TRACE);
    log_each_level("all");
    void *growth = core_api->alloc(growth_size);
    core_api->set_log_level(COG_LOG_WARN);
    log_each_level("warn");
    core_api->free(growth);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
