// The web's smoke run: cog_log at every level below COG_LOG_FATAL, from COG_LOG_TRACE up, then, once memory has grown
// under cog.js's view of it, from COG_LOG_WARN up, which leaves out the version cog_run logs. Its first update quits.

#include <cog.h>

// More than wasm memory starts with, so allocating it grows memory.
constexpr size_t growth_size = 64u << 20;

static void log_each_level(const char *pass) {
    for (cog_log_level level = COG_LOG_TRACE; level < COG_LOG_FATAL; level++)
        cog_log(level, "%s %d", pass, (int)level);
}

static void update(void *) {
    cog_quit();
}

int main(void) {
    cog_set_log_level(COG_LOG_TRACE);
    log_each_level("all");
    void *growth = cog_alloc(growth_size);
    cog_set_log_level(COG_LOG_WARN);
    log_each_level("warn");
    cog_free(growth);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
