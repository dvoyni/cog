// The web's smoke run: a game that logs each update and quits in its third.

#include <cog.h>

static int updates;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d", ++updates);
    if (updates == 3) cog_quit();
}

int main(void) {
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
