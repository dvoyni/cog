// The web's smoke run: a game that logs each update and logs at COG_LOG_FATAL in its third.

#include <cog.h>

static int updates;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d", ++updates);
    if (updates == 3) cog_log(COG_LOG_FATAL, "fatal in update 3");
}

int main(void) {
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
