// The web's smoke run: a game that holds two WebSockets open to an echo, one of which lets 10 bytes wait, sends two
// messages of 3 bytes on each, and logs what it reads of them, the suspend and the resume, as the page is hidden and
// shown again. Once both have been read to their end it opens a third, sends on it at once and quits.

#include <cog.h>

static const cog_core_api *core_api;         // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_network_api *network_api;   // got right after the composition

static cog_websocket kept, limited;
static bool has_sent;
static int kept_count;

static void send_text(cog_websocket websocket, const char *text, size_t size) {
    network_api->websocket_send(websocket, (cog_bytes){text, size}, true);
}

static int log_messages(cog_websocket websocket, const char *name) {
    int count = 0;
    for (cog_websocket_message message; network_api->websocket_receive(websocket, &message); count++)
        core_api->log(COG_LOG_INFO, "%s got %.*s", name, (int)message.data.size, (const char *)message.data.ptr);
    return count;
}

static void update(void *) {
    // In a frame, not in main, so that the page has loaded. smoke.js leads the address to its server.
    if (!kept.id) {
        kept = network_api->websocket_open(
            &(cog_websocket_desc){.url = "ws://game.example/websocket/echo-released/kept"});
        limited = network_api->websocket_open(
            &(cog_websocket_desc){.url = "ws://game.example/websocket/echo-released/limited", .max_unread = 10});
    }
    if (!has_sent) {
        if (network_api->websocket_get_state(kept) != COG_WEBSOCKET_OPEN ||
            network_api->websocket_get_state(limited) != COG_WEBSOCKET_OPEN) return;
        has_sent = true;
        for (int i = 0; i < 2; i++) {
            send_text(kept, i ? "two" : "one", 3);
            send_text(limited, i ? "two" : "one", 3);
        }
        core_api->log(COG_LOG_INFO, "sent");
        return;
    }
    bool is_limited_closed = network_api->websocket_get_state(limited) == COG_WEBSOCKET_CLOSED;
    kept_count += log_messages(kept, "kept");
    log_messages(limited, "limited");
    if (kept_count < 2 || !is_limited_closed) return;
    core_api->log(COG_LOG_INFO, "kept %s, limited closed with %d",
                  network_api->websocket_get_state(kept) == COG_WEBSOCKET_OPEN ? "open" : "not open",
                  network_api->websocket_get_close_code(limited));
    send_text(network_api->websocket_open(&(cog_websocket_desc){.url = "ws://game.example/websocket/note/last"}),
              "goodbye", 7);
    platform_api->quit();
}

static void suspend(void *) {
    core_api->log(COG_LOG_INFO, "suspend");
}

static void resume(void *) {
    core_api->log(COG_LOG_INFO, "resume");
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    network_api = cog_network_api_get();
    platform_api->on_update(update, nullptr);
    platform_api->on_app_suspend(suspend, nullptr);
    platform_api->on_app_resume(resume, nullptr);
    cog_run();
    return 0;
}
