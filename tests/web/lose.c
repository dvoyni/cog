// The web's smoke run: a game asking for a window that loses its device as it first renders, through
// platform_api->test_lose_device as a debug key would, and logs each update, render and lost event. The first render clears the
// screen to red, and each after it, on the new device, to green; the second reads back a pixel of the screen, logged
// as its four bytes once read.

#include <cog.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_gfx_api *gfx_api; // got right after the composition

static int updates, renders;
static cog_gfx_readback pixel;

static void update(void *) {
    core_api->log(COG_LOG_INFO, "update %d", ++updates);
    if (!pixel.id || gfx_api->readback_poll(pixel) == COG_GFX_READBACK_PENDING) return;
    cog_bytes read = gfx_api->readback_get_data(pixel);
    const uint8_t *bytes = read.ptr;
    if (read.size == 4) core_api->log(COG_LOG_INFO, "read %u %u %u %u", bytes[0], bytes[1], bytes[2], bytes[3]);
    else core_api->log(COG_LOG_INFO, "read nothing");
    gfx_api->readback_close(pixel);
    pixel = (cog_gfx_readback){};
}

static void render(void *, cog_gfx_texture target) {
    core_api->log(COG_LOG_INFO, "render %d", ++renders);
    cog_vec4 clear = renders == 1 ? (cog_vec4){1, 0, 0, 1} : (cog_vec4){0, 1, 0, 1};
    gfx_api->pass_begin(&(cog_gfx_pass){.color[0] = {.texture = target, .clear = clear}});
    gfx_api->pass_end();
    if (renders == 1) platform_api->test_lose_device();
    if (renders == 2) pixel = gfx_api->read_texture(target, &(cog_gfx_texture_region){.size = {1, 1}});
}

static void lost(void *) {
    core_api->log(COG_LOG_INFO, "lost");
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    platform_api->set_window_title("lose");
    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    gfx_api->on_lost(lost, nullptr);
    cog_run();
    return 0;
}
