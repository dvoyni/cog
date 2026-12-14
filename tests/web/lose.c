// The web's smoke run: a game asking for a window that loses its device as it first renders, through
// cog_test_lose_device as a debug key would, and logs each update, render and lost event.

#include <cog.h>
#include <cog_test.h>

static int updates, renders;

static void update(void *) {
    cog_log(COG_LOG_INFO, "update %d", ++updates);
}

static void render(void *, cog_gfx_texture) {
    cog_log(COG_LOG_INFO, "render %d", ++renders);
    if (renders == 1) cog_test_lose_device();
}

static void lost(void *) {
    cog_log(COG_LOG_INFO, "lost");
}

int main(void) {
    cog_set_window_title("lose");
    cog_on_update(update, nullptr);
    cog_on_render(render, nullptr);
    cog_on_gfx_lost(lost, nullptr);
    cog_run();
    return 0;
}
