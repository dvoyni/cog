// The web's smoke run: a game that sends a request to a server and, once it is answered, sends two more, one of them
// with a linger, and quits, so its frames end with both in flight.

#include <cog.h>

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_network_api *network_api;   // got right after the composition

static cog_request news;

static void update(void *) {
    // In a frame, not in main, so that the page has loaded and smoke.js stands in for the server.
    if (!news.id) news = network_api->request_send(&(cog_request_desc){.url = "https://game.example/news"});
    if (network_api->request_get_state(news) == COG_REQUEST_PENDING) return;
    cog_bytes body = network_api->request_get_body(news);
    core_api->log(COG_LOG_INFO, "answered %d %.*s", network_api->request_get_status(news), (int)body.size,
                  body.size ? (const char *)body.ptr : "");
    network_api->request_send(&(cog_request_desc){.url = "https://game.example/score",
                                                  .method = "POST",
                                                  .body = {"12", 2},
                                                  .linger = 5});
    network_api->request_send(&(cog_request_desc){.url = "https://game.example/ranks"});
    platform_api->quit();
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    network_api = cog_network_api_get();
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
