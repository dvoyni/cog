// The web's smoke run: a windowless game at the default rate, which logs each update with core_api->get_time, the suspend
// and the resume, as the page is hidden and shown again.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition

static int updates;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d %f", ++updates, core_api->get_time());
}

static void suspend(void *) {
    core_api->log(COG_LOG_INFO, "suspend");
}

static void resume(void *) {
    core_api->log(COG_LOG_INFO, "resume");
}

int main(void) {
    cog_plugin_register_builtins();
    core_api = cog_core_api_get();
    cog_on_update(update, nullptr);
    cog_on_app_suspend(suspend, nullptr);
    cog_on_app_resume(resume, nullptr);
    cog_run();
    return 0;
}
