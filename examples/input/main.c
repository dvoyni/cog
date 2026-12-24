// The input example: a 1280 by 720 window showing, as text, what the game reads from its input each update. It is
// written against cog.h alone, its square pixels made in code, so it reads no files. What to try:
//
// - Keys: hold the keys at W, A, S and D on a US keyboard to move the marker, an entity the update finds through a
//   query. The prompt names them with platform_api->key_get_label, so it reads Z Q S D on AZERTY, and those same keys move it.
//   Tap a key quickly: its press and its release both count, even for a tap shorter than an update. Every key held
//   is listed by its label.
// - Text: press Enter, or tap the text lines on a touch screen, to turn text input on, type, and press Enter or tap
//   them again to turn it off; Backspace deletes, and repeats while held. On a phone the tap brings up the on-screen
//   keyboard. Accented letters typed through a macOS input source, or a dead key such as Option-E then E on the US
//   layout, appear on the line. The default font draws Latin-1 alone. The marker holds still while text
//   input is on, as a game's would while a text field has focus.
// - Mouse: move it over the window, press each of its five buttons, and turn its wheel; a trackpad's scroll gives
//   fractions of a notch. Click to lock the cursor: it hides and holds still, and the mouse's movement turns the
//   pointer, another entity found through a query, until Escape unlocks it.
// - Touch: on a touch screen, put fingers down: each is listed with its id, and the first also drives the mouse.
// - Gamepads: connect up to four, such as Xbox, PlayStation or Switch Pro pads. Each fills a slot with its name, the
//   family whose button art a game would show, sticks, triggers and face buttons by position: south, east, west and
//   north. Each connection and disconnection is shown, and south rumbles the pad. On macOS, pads are read once the
//   window is open.
// - Focus: hold keys, mouse buttons or a pad's buttons and switch to another app: everything held is released, the
//   loss is shown, and a cursor lock is let go.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const cog_core_api *core_api; // got right after the composition
static const cog_platform_api *platform_api; // got right after the composition
static const cog_text_input_api *text_input_api; // got right after the composition
static const cog_gfx_api *gfx_api;           // got right after the composition
static const cog_ecs_api *ecs_api;           // got right after the composition
static const cog_scene_api *scene_api;       // got right after the composition

enum { RATE = 60 };   // updates per second

static const cog_color background = {24, 24, 40, 255}, heading_color = {255, 200, 60, 255},
                       field_color = {120, 220, 255, 255}, dim = {60, 64, 96, 255}, white = {255, 255, 255, 255};

static cog_scene scene;
static cog_gfx_font font;

// ---- text lines

// Text blocks are placed by their top-left corner, one unit a pixel, 26 pixels a line. The left column's headings
// start at left_column_x, and its lines are indented from them.
static const cog_gfx_text_style line_style = {.size = 18, .pivot = {-0.5f, 0.5f}};
enum { LINE = 26 };
static const float left_column_x = -620;

// A line of text, shown by an entity in color, its top left at x, y; the entity is alive once buffer is drained.
static cog_gfx_text line_at(cog_command_buffer buffer, float x, float y, cog_color color) {
    cog_transform transform = {{x, y, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_text text = {.text = gfx_api->text_create(core_api->new_resource_id(), font, "", &line_style), .color = color};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->text_component()},
                                            (const void *const[]){&transform, &text}, 2, nullptr);
    return text.text;
}

// Sets a line's text; it is laid out again, and its glyph mesh rebuilt, only when the text changes.
[[gnu::format(printf, 2, 3)]] static void show(cog_gfx_text line, const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    gfx_api->text_update(line, text, &line_style);
}

// Appends ", " and item to list, a buffer of size bytes, unless it would overflow.
static void list_add(char *list, size_t size, const char *item) {
    size_t length = strlen(list);
    snprintf(list + length, size - length, "%s%s", length ? ", " : "", item);
}

// ---- squares: the marker, the pointer and their backdrops, all tinted from one white sprite

enum { SQUARE = 4 };   // pixels
static uint8_t square_pixels[SQUARE * SQUARE * 4];   // white, RGBA
static cog_gfx_sprite centred, from_left;   // pivots at the centre, and at the left edge's middle for the pointer

// An entity showing sprite at size, tinted color, at x, y and depth z, nearer the camera for larger z, and carrying
// tag unless it is 0; alive once buffer is drained.
static void square_at(cog_command_buffer buffer, cog_gfx_sprite sprite, cog_vec2 size, cog_color color, float x,
                      float y, float z, cog_component tag) {
    cog_transform transform = {{x, y, z}, cog_quat_identity(), {1, 1, 1}};
    cog_sprite shown = {sprite, size, color};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), tag},
                                            (const void *const[]){&transform, &shown, nullptr}, tag ? 3 : 2, nullptr);
}

// The local transforms of every entity query finds, its first term cog_transform, through visit.
static void each_transform(cog_query query, void (*visit)(cog_transform *transform, void *payload), void *payload) {
    uint32_t count;
    cog_chunk *chunks = ecs_api->query_chunks(query, &count);
    for (uint32_t chunk = 0; chunk < count; chunk++) {
        cog_transform *transforms = cog_chunk_column(&chunks[chunk], 0);
        for (uint32_t row = 0; row < chunks[chunk].count; row++) visit(&transforms[row], payload);
    }
}

// Unmanaged sprites lose their pixels with the GPU device: they are filled again.
static void on_gfx_lost(void *) {
    gfx_api->sprite_update(centred, COG_BYTES(square_pixels));   // copied
    gfx_api->sprite_update(from_left, COG_BYTES(square_pixels));
}

// ---- keys: the marker

static const cog_vec2 field_centre = {420, 200}, field_size = {320, 220};
enum { MARKER = 24 };   // the marker's side, pixels
static cog_component steered;   // a tag of the game's: what the keys move
static cog_query markers;       // its entities' transforms
static cog_gfx_text keys_prompt, keys_counts, keys_down;
static unsigned presses, releases;
static bool typing;          // text input is on

// Moves a marker by the step, held inside the field.
static void move_marker(cog_transform *transform, void *payload) {
    const cog_vec2 *step = payload;
    float x_max = (field_size.x - MARKER) / 2, y_max = (field_size.y - MARKER) / 2;
    transform->position.x = field_centre.x + cog_clamp(transform->position.x - field_centre.x + step->x, -x_max, x_max);
    transform->position.y = field_centre.y + cog_clamp(transform->position.y - field_centre.y + step->y, -y_max, y_max);
}

static void read_keys(void) {
    show(keys_prompt, "move the marker with %s %s %s %s, the keys at W A S D", platform_api->key_get_label(COG_KEY_W),
         platform_api->key_get_label(COG_KEY_A), platform_api->key_get_label(COG_KEY_S), platform_api->key_get_label(COG_KEY_D));

    char down[200] = "";
    for (cog_key key = COG_KEY_UNKNOWN + 1; key < COG_KEY_COUNT; key++) {
        presses += platform_api->is_key_pressed(key);
        releases += platform_api->is_key_released(key);
        if (platform_api->is_key_down(key)) list_add(down, sizeof down, platform_api->key_get_label(key));
    }
    show(keys_counts, "presses %u, releases %u", presses, releases);
    show(keys_down, "down: %s", *down ? down : "none");

    if (typing) return;
    const float speed = 240.0f / RATE;   // pixels per update
    cog_vec2 step = {(float)(platform_api->is_key_down(COG_KEY_D) - platform_api->is_key_down(COG_KEY_A)) * speed,
                     (float)(platform_api->is_key_down(COG_KEY_W) - platform_api->is_key_down(COG_KEY_S)) * speed};
    each_transform(markers, move_marker, &step);
}

// ---- text

static cog_gfx_text text_prompt, text_line;
static float text_top;   // the text lines' top, in world units: the prompt's top edge, the typed line under it
static char typed[64];

// Appends text, whole characters of it as long as they fit.
static void append_typed(const char *text) {
    size_t length = strlen(typed), add = strlen(text);
    if (length + add >= sizeof typed) {
        add = sizeof typed - 1 - length;
        while (add > 0 && (text[add] & 0xC0) == 0x80) add--;   // text[add] continues the character before it
    }
    memcpy(typed + length, text, add);
    typed[length + add] = 0;
}

// Deletes the last character, all of its UTF-8 bytes.
static void delete_typed(void) {
    size_t length = strlen(typed);
    while (length > 0 && (typed[--length] & 0xC0) == 0x80) {}
    typed[length] = 0;
}

// Whether a finger went down on the text lines: the prompt and the typed line, across the left column. Touches are
// in window pixels from the top left, +Y down; the world's origin is the window's centre, +Y up.
static bool text_lines_tapped(void) {
    cog_size window = platform_api->get_window_size();
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    for (uint32_t i = 0; i < count; i++) {
        if (!touches[i].pressed) continue;
        float x = touches[i].position.x - window.w / 2.0f, y = window.h / 2.0f - touches[i].position.y;
        if (x >= left_column_x && x <= 0 && y <= text_top && y >= text_top - 2 * LINE) return true;
    }
    return false;
}

static void read_text(void) {
    if (platform_api->is_key_pressed(COG_KEY_ENTER) || platform_api->is_key_pressed(COG_KEY_KP_ENTER) || text_lines_tapped()) {
        typing = !typing;
        text_input_api->set_text_input(typing ? COG_TEXT_INPUT_TEXT : COG_TEXT_INPUT_OFF);
        core_api->log(COG_LOG_INFO, "text input %s", typing ? "on" : "off");
    }
    if (typing) {
        append_typed(text_input_api->get_text_input());
        if (platform_api->is_key_pressed(COG_KEY_BACKSPACE) || platform_api->is_key_repeated(COG_KEY_BACKSPACE)) delete_typed();
    }
    show(text_prompt, typing ? "text input on: type, Backspace deletes, Enter or a tap here stops"
                             : "text input off: Enter or a tap here turns it on");
    show(text_line, "> %s%s", typed, typing ? "_" : "");
}

// ---- the mouse: the pointer

static const cog_vec2 dial_centre = {420, -40};
static cog_component turned;   // a tag of the game's: what the locked mouse turns
static cog_query pointers;     // its entities' transforms
static cog_gfx_text mouse_position, mouse_presses, mouse_wheel, mouse_lock;
static const char *const button_names[COG_MOUSE_BUTTON_COUNT] = {"left", "right", "middle", "back", "forward"};
static unsigned button_presses[COG_MOUSE_BUTTON_COUNT];
static cog_vec2 wheel_last, wheel_total;
static float pointer_angle;   // radians, counter-clockwise from the right

static void turn_pointer(cog_transform *transform, void *) {
    transform->rotation = cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, pointer_angle);
}

static void read_mouse(void) {
    char down[64] = "", counts[128] = "";
    for (cog_mouse_button button = 0; button < COG_MOUSE_BUTTON_COUNT; button++) {
        button_presses[button] += platform_api->is_mouse_button_pressed(button);
        if (platform_api->is_mouse_button_down(button)) list_add(down, sizeof down, button_names[button]);
        char count[32];
        snprintf(count, sizeof count, "%s %u", button_names[button], button_presses[button]);
        list_add(counts, sizeof counts, count);
    }
    cog_vec2 position = platform_api->get_mouse_position();
    show(mouse_position, "at (%.0f, %.0f), down: %s", position.x, position.y, *down ? down : "none");
    show(mouse_presses, "presses: %s", counts);

    cog_vec2 wheel = platform_api->get_mouse_wheel();
    if (wheel.x != 0 || wheel.y != 0) {
        wheel_last = wheel;
        wheel_total = cog_vec2_add(wheel_total, wheel);
    }
    show(mouse_wheel, "wheel: last (%.2f, %.2f), total (%.2f, %.2f) notches", wheel_last.x, wheel_last.y,
         wheel_total.x, wheel_total.y);

    // The lock is asked for here and holds from a later frame, while the window has focus.
    bool locked = platform_api->is_cursor_locked();
    if (!locked && platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT)) platform_api->set_cursor_locked(true);
    if (platform_api->is_key_pressed(COG_KEY_ESCAPE)) platform_api->set_cursor_locked(false);
    if (locked) {
        cog_vec2 delta = platform_api->get_mouse_delta();
        pointer_angle -= (delta.x + delta.y) * 0.01f;   // right or down turns it clockwise
        each_transform(pointers, turn_pointer, nullptr);
    }
    show(mouse_lock, locked ? "cursor locked: move the mouse to turn the pointer, Escape unlocks it"
                            : "cursor free: click to lock it");
}

// ---- touches

static cog_gfx_text touch_line;

static void read_touches(void) {
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    char list[200] = "";
    for (uint32_t i = 0; i < count; i++) {
        const cog_touch *touch = &touches[i];
        char item[64];
        snprintf(item, sizeof item, "#%llu (%.0f, %.0f)%s%s", (unsigned long long)touch->id, touch->position.x,
                 touch->position.y, touch->pressed ? " pressed" : "", touch->released ? " released" : "");
        list_add(list, sizeof list, item);
    }
    show(touch_line, "%s", *list ? list : "none");
}

// ---- gamepads

static cog_gfx_text pad_lines[COG_GAMEPAD_COUNT], pad_event;

static const char *pad_name(uint32_t slot) {
    const char *name = platform_api->gamepad_get_name(slot);
    return *name ? name : "(unnamed)";
}

static void read_gamepads(void) {
    static const char *const faces[] = {"south", "east", "west", "north"};
    static const char *const families[COG_GAMEPAD_FAMILY_COUNT] = {"unknown", "Xbox", "PlayStation", "Switch", "Steam"};
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (!platform_api->is_gamepad_connected(slot)) {
            show(pad_lines[slot], "%u  empty", slot);
            continue;
        }
        char down[40] = "";
        for (cog_gamepad_button face = COG_GAMEPAD_SOUTH; face <= COG_GAMEPAD_NORTH; face++)
            if (platform_api->is_gamepad_button_down(slot, face)) list_add(down, sizeof down, faces[face]);
        if (platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_SOUTH)) platform_api->gamepad_rumble(slot, 0.5f, 0.5f, 0.25f);
        show(pad_lines[slot], "%u  %-24.24s  %-11s  L %+.2f %+.2f  R %+.2f %+.2f  LT %.2f  RT %.2f  %s", slot,
             pad_name(slot), families[platform_api->gamepad_get_family(slot)],
             platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_X), platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_Y),
             platform_api->gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_X), platform_api->gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_Y),
             platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_TRIGGER), platform_api->gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_TRIGGER),
             down);
    }
}

// Events come at the start of the update, before it reads the snapshot, which already holds the pad.
static void on_gamepad_connect(void *, uint32_t slot, bool connected) {
    char event[64];
    if (connected)
        snprintf(event, sizeof event, "%u connected: %s", slot, pad_name(slot));
    else
        snprintf(event, sizeof event, "%u disconnected", slot);
    core_api->log(COG_LOG_INFO, "gamepad %s", event);
    show(pad_event, "last event: %s", event);
}

// ---- focus

static cog_gfx_text focus_line;

static void on_focus(void *, bool focused) {
    core_api->log(COG_LOG_INFO, focused ? "focus gained" : "focus lost: everything held is released");
    show(focus_line, focused ? "focus gained" : "focus lost: every key, button and finger held was released");
}

// ---- the update and the scene

static void update(void *) {
    read_text();   // first, so the Enter that turns typing on holds the marker in the same update
    read_keys();
    read_mouse();
    read_touches();
    read_gamepads();
    scene_api->update(scene);
}

// A heading at x, y.
static void heading(cog_command_buffer buffer, float x, float y, const char *text) {
    show(line_at(buffer, x, y, heading_color), "%s", text);
}

int main(void) {
    cog_plugin_register_builtins();
    cog_decoder_register_builtins();
    core_api = cog_core_api_get();
    platform_api = cog_platform_api_get();
    text_input_api = cog_text_input_api_get();
    gfx_api = cog_gfx_api_get();
    ecs_api = cog_ecs_api_get();
    scene_api = cog_scene_api_get();
    platform_api->set_window_title("cog: input");
    platform_api->set_window_size((cog_size){1280, 720});
    platform_api->set_update_rate(RATE, 0);

    // One unit is one pixel, the origin at the window's centre, +Y up. The camera, the lines and the squares are
    // entities, made through one command buffer and alive once it is drained.
    cog_world world = ecs_api->world_create();
    scene = scene_api->create(world);
    cog_command_buffer buffer = ecs_api->world_get_command_buffer(world);
    cog_transform origin = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_camera camera = {.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = background};
    ecs_api->command_buffer_create_entities(buffer, 1,
                                            (const cog_component[]){scene_api->transform_component(), scene_api->camera_component()},
                                            (const void *const[]){&origin, &camera}, 2, nullptr);
    font = gfx_api->font_get("cog:fonts/default");

    memset(square_pixels, 255, sizeof square_pixels);
    cog_gfx_atlas atlas = gfx_api->atlas_create(core_api->new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    centred = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(square_pixels), (cog_size){SQUARE, SQUARE},
                                    nullptr);   // copied
    from_left = gfx_api->atlas_insert(core_api->new_resource_id(), atlas, COG_BYTES(square_pixels),
                                      (cog_size){SQUARE, SQUARE}, &(cog_gfx_sprite_desc){.pivot = {-0.5f, 0}});

    // The left column, a heading and the lines under it for each device.
    const float x = left_column_x, indent = x + 20, gap = LINE + 12;
    float y = 340;
    heading(buffer, x, y, "Keys");
    keys_prompt = line_at(buffer, indent, y -= LINE, white);
    keys_counts = line_at(buffer, indent, y -= LINE, white);
    keys_down = line_at(buffer, indent, y -= LINE, white);
    heading(buffer, x, y -= gap, "Text");
    text_top = y -= LINE;
    text_prompt = line_at(buffer, indent, y, white);
    text_line = line_at(buffer, indent, y -= LINE, field_color);
    heading(buffer, x, y -= gap, "Mouse");
    mouse_position = line_at(buffer, indent, y -= LINE, white);
    mouse_presses = line_at(buffer, indent, y -= LINE, white);
    mouse_wheel = line_at(buffer, indent, y -= LINE, white);
    mouse_lock = line_at(buffer, indent, y -= LINE, white);
    heading(buffer, x, y -= gap, "Touches");
    touch_line = line_at(buffer, indent, y -= LINE, white);
    heading(buffer, x, y -= gap, "Focus");
    focus_line = line_at(buffer, indent, y -= LINE, white);
    show(focus_line, "switch to another app while holding something");

    // Gamepads across the bottom.
    heading(buffer, x, y -= gap, "Gamepads");
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        pad_lines[slot] = line_at(buffer, indent, y -= LINE, white);
    pad_event = line_at(buffer, indent, y -= LINE, white);
    show(pad_event, "last event: none");

    // The marker's field and the pointer's dial on the right, the marker and the pointer each tagged with what moves
    // it, and found by a query of the tag.
    steered = ecs_api->component_register("input.steered", 0);
    turned = ecs_api->component_register("input.turned", 0);
    markers = ecs_api->query_create(world, (const cog_term[]){{scene_api->transform_component(), 0}, {steered, 0}}, 2);
    pointers = ecs_api->query_create(world, (const cog_term[]){{scene_api->transform_component(), 0}, {turned, 0}}, 2);
    square_at(buffer, centred, field_size, dim, field_centre.x, field_centre.y, 0, 0);
    square_at(buffer, centred, (cog_vec2){MARKER, MARKER}, heading_color, field_centre.x, field_centre.y, 1, steered);
    square_at(buffer, centred, (cog_vec2){180, 180}, dim, dial_centre.x, dial_centre.y, 0, 0);
    square_at(buffer, from_left, (cog_vec2){80, 6}, field_color, dial_centre.x, dial_centre.y, 1, turned);
    square_at(buffer, centred, (cog_vec2){14, 14}, white, dial_centre.x, dial_centre.y, 2, 0);
    ecs_api->world_submit(world, buffer);
    ecs_api->world_drain_buffers(world);

    platform_api->on_gamepad_connect(on_gamepad_connect, nullptr);
    platform_api->on_window_focus(on_focus, nullptr);
    gfx_api->on_lost(on_gfx_lost, nullptr);
    platform_api->on_update(update, nullptr);
    cog_run();
    return 0;
}
