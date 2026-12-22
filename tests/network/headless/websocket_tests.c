// Headless network's WebSockets: nothing is sent, and each is CONNECTING until the next frame and then CLOSED with
// 1006, the same each run, with nothing logged (architecture.md, Headless network).

#include "cog.h"
#include "run.h"
#include "test.h"

static const cog_websocket_desc plain = {.url = "wss://game.example/play"};

static cog_websocket opened_by_update;

static bool send_text(cog_websocket websocket, const char *text) {
    return network_api->websocket_send(websocket, (cog_bytes){text, strlen(text)}, true);
}

static void print_websocket(const char *when, cog_websocket websocket) {
    printf("%s: %d, code %d, unsent %zu\n", when, network_api->websocket_get_state(websocket),
           network_api->websocket_get_close_code(websocket), network_api->websocket_get_unsent(websocket));
}

// Opens one in the first update, and says what each update reads of it.
static void open_and_print(void *) {
    if (updates++ == 0) opened_by_update = network_api->websocket_open(&plain);
    print_websocket("update", opened_by_update);
}

static int check_frames(void *) {
    cog_websocket opened = network_api->websocket_open(&plain), closed = network_api->websocket_open(&plain);
    printf("sent %d %d\n", send_text(opened, "hello"), send_text(closed, "bye"));
    print_websocket("opened", opened);
    network_api->websocket_close(closed);
    if (!platform_api->test_step()) return 1;
    print_websocket("stepped", opened);
    cog_websocket_message message;
    printf("sent %d, received %d\n", send_text(opened, "hello"), network_api->websocket_receive(opened, &message));
    if (!platform_api->test_step()) return 1;
    network_api->websocket_close(opened);
    network_api->websocket_close(opened_by_update);
    return 0;
}

TEST_CHILD(opens_on_headless) {
    test_register_headless();
    test_get_apis();
    // Before the run, as in main() after the composition.
    cog_websocket early = network_api->websocket_open(&plain);
    print_websocket("early", early);
    platform_api->on_update(open_and_print, nullptr);
    core_api->set_log_level(COG_LOG_WARN);
    CHECK_EQ_INT(0, cog_test_run(&(cog_test_desc){}, check_frames, nullptr));
    print_websocket("early", early);
    network_api->websocket_close(early);
}

TEST(a_websocket_is_connecting_until_the_next_frame_and_then_closed_with_1006_the_same_each_run) {
    for (int run = 0; run < 2; run++) {
        struct test_child child;
        SPAWN(opens_on_headless, &child);
        CHECK_EQ_INT(0, child.exit_code);
        CHECK_EQ_STR("early: 0, code 0, unsent 0\n"
                     "sent 1 1\n"
                     "opened: 0, code 0, unsent 5\n"
                     "update: 0, code 0, unsent 0\n"
                     "stepped: 2, code 1006, unsent 0\n"
                     "sent 0, received 0\n"
                     "update: 2, code 1006, unsent 0\n"
                     "early: 2, code 1006, unsent 0\n",
                     child.output);
    }
}
