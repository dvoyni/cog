// The network example: a request and a WebSocket, each behind a button, and nothing sent before one is pressed. It asks
// GitHub for cog's latest release, and talks to Postman's public echo server, which sends back what it is sent and is
// kept by others, so it may be gone one day. The WebSocket is dialled again when it drops, the pattern a game copies:
// update_server, below. On Android it needs `--permission android.permission.INTERNET` from cogtool. What to look for:
//
// - "Ask for cog's latest release" shows the release's name, such as "The latest release: v0.1.0". GitHub answers so
//   many an hour, then 403, which is an answer too, shown as "The server answered 403".
// - "Talk to an echo server" opens the WebSocket, sends "Hello 1", then "Hello 2" and so on, one every 5 seconds, and
//   shows each as it comes back.
// - With the network gone, the line under it says within 15 seconds that the server cannot be reached, and counts down
//   to dialling again: 1 second after a WebSocket that worked, then 2, 4, 8 and 16. After five dials with nothing heard
//   it gives up. With the network back before that, the hellos go on by themselves.
// - Either button pressed again begins again, at once.
// - Without a network both say they cannot reach the server. The log has a warning each time, saying why, and no error;
//   a browser writes an error line of its own beside it.
//
// Closing the window ends it.

#include <cog.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define RELEASE_URL "https://api.github.com/repos/dvoyni/cog/releases/latest"
#define ECHO_URL    "wss://ws.postman-echo.com/raw"

static constexpr double HELLO_EVERY = 5;       // seconds between what is sent, so that there is something to hear
static constexpr double QUIET_LIMIT = 15;      // seconds with nothing heard before the WebSocket is taken for dead
static constexpr float  CONNECT_TIMEOUT = 10;  // seconds, under QUIET_LIMIT, which counts from the dial
enum { MOST_DIALS = 5 };                       // with nothing heard in a row, before giving up

static const cog_core_api *core_api;           // got right after the composition
static const cog_platform_api *platform_api;   // got right after the composition
static const cog_gfx_api *gfx_api;             // got right after the composition
static const cog_ecs_api *ecs_api;             // got right after the composition
static const cog_scene_api *scene_api;         // got right after the composition
static const cog_ui_api *ui_api;               // got right after the composition
static const cog_network_api *network_api;     // got right after the composition

// The units the camera shows down the window: the screen grows with it.
enum { SCREEN_HEIGHT = 480, COLUMN_WIDTH = 420 };

static constexpr float LABEL_SIZE = 16;
static constexpr cog_color INK = {236, 236, 244, 255}, DIM_INK = {150, 154, 176, 255}, BACKGROUND = {24, 26, 40, 255},
                           BUTTON = {78, 88, 140, 255}, BUTTON_HOVERED = {104, 118, 184, 255},
                           BUTTON_PRESSED = {140, 156, 226, 255}, FOCUSED = {196, 150, 64, 255};

static cog_world world;
static cog_scene scene;
static cog_ui ui;
static cog_command_buffer buffer;   // what the screen is recorded into
static cog_entity release_button, server_button;
static cog_gfx_text release_line, server_line, heard_line;

[[gnu::format(printf, 2, 3)]] static void show(cog_gfx_text line, const char *format, ...) {
    char string[160];
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(string, sizeof string, format, arguments);
    va_end(arguments);
    gfx_api->text_update(line, string, nullptr);
}

// ---- the request: sent, then polled each update until it is no longer PENDING

static cog_request release;

static void ask_for_release(void) {
    network_api->request_close(release);
    // GitHub refuses a request that names no User-Agent, and not every system's client sends one of its own.
    static const cog_request_header headers[] = {{"User-Agent", "cog-example"},
                                                 {"Accept", "application/vnd.github+json"}};
    release = network_api->request_send(&(cog_request_desc){
        .url = RELEASE_URL, .headers = headers, .header_count = sizeof headers / sizeof *headers});
    show(release_line, "Asking...");
}

// Shows the release's name, the first "name" in GitHub's JSON, which comes before those of the release's files. A game
// that reads more than one word reads JSON with a library.
static void show_release_name(cog_bytes body) {
    static const char key[] = "\"name\":\"";
    enum { KEY_SIZE = sizeof key - 1 };
    const char *json = body.ptr, *name = nullptr, *close = nullptr;
    for (size_t at = 0; !name && at + KEY_SIZE <= body.size; at++)
        if (memcmp(json + at, key, KEY_SIZE) == 0) name = json + at + KEY_SIZE;
    if (name) close = memchr(name, '"', (size_t)(json + body.size - name));
    if (close) show(release_line, "The latest release: %.*s", (int)(close - name), name);
    else show(release_line, "The latest release has no name");
}

static void update_release(void) {
    if (!release.id) return;
    cog_request_state state = network_api->request_get_state(release);
    if (state == COG_REQUEST_PENDING) return;
    int status = network_api->request_get_status(release);
    if (state == COG_REQUEST_FAILED) show(release_line, "Cannot reach the server");
    else if (status != 200) show(release_line, "The server answered %d", status);
    else show_release_name(network_api->request_get_body(release));
    network_api->request_close(release);
    release = (cog_request){};
}

// ---- the WebSocket: read each update, and dialled again when it closes or goes quiet

static cog_websocket server;
static double heard_at;       // when the last message came, or the dial began
static double dial_at;        // when to dial next
static int dials;             // since the last message
static bool is_wanted;        // the button was pressed, so nothing is dialled before
static double hello_at;       // when to send next
static int hello_count;

static void dial(void) {
    server = network_api->websocket_open(&(cog_websocket_desc){.url = ECHO_URL, .timeout = CONNECT_TIMEOUT});
    heard_at = hello_at = core_api->get_time();
    dials++;
}

static void talk_to_server(void) {
    network_api->websocket_close(server);
    is_wanted = true;
    dials = 0;
    dial();
}

static void send_hello(double now) {
    char hello[32];
    int size = snprintf(hello, sizeof hello, "Hello %d", ++hello_count);
    network_api->websocket_send(server, (cog_bytes){hello, (size_t)size}, true);
    hello_at = now + HELLO_EVERY;
}

static void update_server(void) {
    double now = core_api->get_time();
    if (server.id) {
        // Before the messages, so that a CLOSED one has no more to come.
        cog_websocket_state state = network_api->websocket_get_state(server);
        cog_websocket_message message;
        while (network_api->websocket_receive(server, &message)) {
            heard_at = now;
            dials = 0;
            show(heard_line, "It sent back: %.*s", (int)message.data.size, (const char *)message.data.ptr);
        }
        if (state == COG_WEBSOCKET_OPEN && now >= hello_at) send_hello(now);
        if (state != COG_WEBSOCKET_CLOSED && now - heard_at < QUIET_LIMIT) return;
        network_api->websocket_close(server);
        server = (cog_websocket){};
        dial_at = now + (1 << dials);   // 1 s after one that worked, then 2, 4, 8...
    } else if (dials < MOST_DIALS && now >= dial_at) {
        dial();
    }
}

static void show_server(void) {
    if (server.id) {
        bool is_open = network_api->websocket_get_state(server) == COG_WEBSOCKET_OPEN;
        show(server_line, is_open ? "Connected" : "Connecting...");
    } else if (dials < MOST_DIALS) {
        show(server_line, "Cannot reach the server: dialling in %.0f s", ceil(dial_at - core_api->get_time()));
    } else {
        show(server_line, "Cannot reach the server: gave up");
    }
}

// ---- the screen

// Records an element under parent, last among its children.
static cog_entity add_element(cog_entity parent, cog_ui_element element) {
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->node_component(), ui_api->element_component(),
                                scene_api->visibility_component()},
        (const void *const[]){&(cog_node){.parent = parent}, &element,
                              &(cog_visibility){.visible = true, .layers = 1}},
        3, &entity);
    return entity;
}

// Adds an element showing string, its text made here and put into element.
static cog_gfx_text add_label(cog_entity parent, const char *string, cog_ui_element element) {
    element.text = gfx_api->text_create(core_api->new_resource_id(), gfx_api->font_get("cog:fonts/default"), string,
                                        &(cog_gfx_text_style){.size = LABEL_SIZE});
    add_element(parent, element);
    return element.text;
}

// Adds a line that says how things stand, wrapped where the window is narrow.
static cog_gfx_text add_line(cog_entity parent, const char *string) {
    return add_label(parent, string, (cog_ui_element){
        .color = DIM_INK, .flags = COG_UI_AUTO_HEIGHT | COG_UI_WRAP, .width_share = 1});
}

static cog_entity add_button(cog_entity parent, const char *string) {
    cog_entity button = add_element(parent, (cog_ui_element){
        .color = BUTTON, .flags = COG_UI_FOCUSABLE | COG_UI_AUTO_HEIGHT, .width_share = 1, .align_x = COG_UI_CENTER,
        .align_y = COG_UI_CENTER, .padding = {12, 8, 12, 8}});
    ecs_api->command_buffer_add(buffer, &button, 1, ui_api->looks_component(),
                                &(cog_ui_looks){{{COG_UI_HOVERED, BUTTON_HOVERED, {}},
                                                 {COG_UI_FOCUSED, FOCUSED, {}},
                                                 {COG_UI_PRESSED, BUTTON_PRESSED, {}}}});
    add_label(button, string, (cog_ui_element){.color = INK, .flags = COG_UI_AUTO_SIZE});
    return button;
}

static void add_screen(void) {
    cog_entity camera;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->camera_component(),
                                scene_api->node_component()},
        (const void *const[]){&(cog_transform){{0, 0, 0}, cog_quat_identity(), {1, 1, 1}},
                              &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .height = SCREEN_HEIGHT,
                                            .layers = 1, .clear_color = BACKGROUND},
                              &(cog_node){}},
        3, &camera);
    cog_entity root = add_element(camera, (cog_ui_element){
        .flags = COG_UI_FILL, .layout = COG_UI_VERTICAL, .align_x = COG_UI_CENTER, .align_y = COG_UI_CENTER});
    cog_entity column = add_element(root, (cog_ui_element){
        .flags = COG_UI_AUTO_HEIGHT, .width_share = 1, .max_width = COLUMN_WIDTH, .layout = COG_UI_VERTICAL, .gap_y = 12});

    release_button = add_button(column, "Ask for cog's latest release");
    release_line = add_line(column, "Not asked yet");
    server_button = add_button(column, "Talk to an echo server");
    server_line = add_line(column, "Not connected yet");
    heard_line = add_line(column, "Nothing heard yet");
}

static bool is_same(cog_entity one, cog_entity other) {
    return one.index == other.index && one.generation == other.generation;
}

static void update(void *) {
    ui_api->input(ui);
    uint32_t count;
    const cog_ui_interaction *interactions = ui_api->get_interactions(ui, &count);
    for (uint32_t i = 0; i < count; i++) {
        if (interactions[i].kind != COG_UI_CLICK) continue;
        if (is_same(interactions[i].entity, release_button)) ask_for_release();
        else if (is_same(interactions[i].entity, server_button)) talk_to_server();
    }
    update_release();
    if (is_wanted) {
        update_server();
        show_server();
    }
    ui_api->update(ui);
    scene_api->update(scene);
}

static void render(void *, cog_gfx_texture target) {
    scene_api->render_forward(scene, target);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    ui_api = cog_ui_api_get();
    network_api = cog_network_api_get();

    platform_api->set_window_title("cog: network");
    platform_api->set_window_size((cog_size){800, 600});
    world = ecs_api->world_create();
    scene = scene_api->create(world);
    ui = ui_api->create(scene);
    buffer = ecs_api->world_get_command_buffer(world);
    add_screen();
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);
    ui_api->focus(ui, release_button);

    platform_api->on_update(update, nullptr);
    platform_api->on_render(render, nullptr);
    cog_run();
    return 0;
}
