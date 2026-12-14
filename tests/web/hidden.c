// The web's smoke run: a windowless game at the default rate, which logs each update with cog_get_time, the suspend
// and the resume, as the page is hidden and shown again.

#include <cog.h>

static int updates;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d %f", ++updates, cog_get_time());
}

static void suspend(void *) {
    cog_log(COG_LOG_INFO, "suspend");
}

static void resume(void *) {
    cog_log(COG_LOG_INFO, "resume");
}

int main(void) {
    cog_on_update(update, nullptr);
    cog_on_app_suspend(suspend, nullptr);
    cog_on_app_resume(resume, nullptr);
    cog_run();
    return 0;
}
