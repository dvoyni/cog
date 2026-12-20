// The minimal example: a game that quits on its first update, so it ends at once.

#include <cog.h>

static void update(void *payload) {
    (void)payload;
    cog_quit();
}

int main(void) {
    cog_plugin_register_builtins();
    cog_on_update(update, NULL);
    cog_run();
    return 0;
}
