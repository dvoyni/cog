// The web's smoke run: a windowless game at the default rate, which logs main, then each update with cog_get_time,
// logging an error should the time ever decrease.

#include <cog.h>

static int updates;
static double last_time;

static void update(void *) {
    double time = cog_get_time();
    if (time < last_time) cog_log(COG_LOG_ERROR, "cog_get_time decreased from %f to %f", last_time, time);
    last_time = time;
    cog_log(COG_LOG_INFO, "update %d %f", ++updates, time);
}

int main(void) {
    cog_log(COG_LOG_INFO, "main");
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
