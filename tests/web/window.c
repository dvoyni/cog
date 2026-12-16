// The web's smoke run: a game that asks for a window, which needs WebGPU, and logs each update.

#include <cog.h>

static int updates;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d", ++updates);
}

int main(void) {
    cog_set_window_title("window");
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
