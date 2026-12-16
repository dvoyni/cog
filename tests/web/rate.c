// The web's smoke run: a windowless game at 30 updates a second, which logs each update. Its main takes arguments,
// which the web passes none of.

#include <cog.h>

static int updates;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d", ++updates);
}

int main(int argc, char **argv) {
    cog_log(COG_LOG_INFO, "main %d %s", argc, argv[argc] ? "argv not ended" : "argv ended");
    cog_set_update_rate(30, 0.25f);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
