// The input example: a 1280 by 720 window showing, as text, what the game reads from its input each update. It is
// written against cog.h alone, its square pixels made in code, so it reads no files. What to try:
//
// - Keys: hold the keys at W, A, S and D on a US keyboard to move the marker. The prompt names them with
//   cog_key_get_label, so it reads Z Q S D on AZERTY, and those same keys move it. Tap a key quickly: its press and
//   its release both count, even for a tap shorter than an update. Every key held is listed by its label.
// - Text: press Enter, or tap the text lines on a touch screen, to turn text input on, type, and press Enter or tap
//   them again to turn it off; Backspace deletes, and repeats while held. On a phone the tap brings up the on-screen
//   keyboard. Accented letters typed through a macOS input source, or a dead key such as Option-E then E on the US
//   layout, appear on the line. The default font draws Latin-1 alone. The marker holds still while text
//   input is on, as a game's would while a text field has focus.
// - Mouse: move it over the window, press each of its five buttons, and turn its wheel; a trackpad's scroll gives
//   fractions of a notch. Click to lock the cursor: it hides and holds still, and the mouse's movement turns the
//   pointer until Escape unlocks it.
// - Touch: on a touch screen, put fingers down: each is listed with its id, and the first also drives the mouse.
// - Gamepads: connect up to four, such as Xbox, PlayStation or Switch Pro pads. Each fills a slot with its name,
//   sticks, triggers and face buttons by position: south, east, west and north. Each connection and disconnection is
//   shown, and south rumbles the pad. On macOS, pads are read once the window is open.
// - Focus: hold keys, mouse buttons or a pad's buttons and switch to another app: everything held is released, the
//   loss is shown, and a cursor lock is let go.
//
// Closing the window, or Cmd-Q, ends it.

#include <cog.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

// A text node, its top left at x, y.
static cog_legacy_node line_at(float x, float y, cog_color color) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_text(node, font, "", &line_style);
    cog_legacy_node_set_text_color(node, color);
    cog_legacy_node_set_position(node, (cog_vec3){x, y, 0});
    return node;
}

// Sets a line's text; its mesh is rebuilt only when the text changes.
[[gnu::format(printf, 2, 3)]] static void show(cog_legacy_node line, const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    cog_legacy_node_set_text(line, font, text, &line_style);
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

// A sprite node of size, tinted color, at x, y and depth z: nearer the camera for larger z.
static cog_legacy_node square_at(cog_gfx_sprite sprite, cog_vec2 size, cog_color color, float x, float y, float z) {
    cog_legacy_node node = cog_legacy_node_create(scene, (cog_legacy_node){});
    cog_legacy_node_set_sprite(node, sprite, size);
    cog_legacy_node_set_sprite_color(node, color);
    cog_legacy_node_set_position(node, (cog_vec3){x, y, z});
    return node;
}

// Unmanaged sprites lose their pixels with the GPU device: they are filled again.
static void on_gfx_lost(void *) {
    cog_gfx_sprite_update(centred, COG_BYTES(square_pixels));   // copied
    cog_gfx_sprite_update(from_left, COG_BYTES(square_pixels));
}

// ---- keys: the marker

static const cog_vec2 field_centre = {420, 200}, field_size = {320, 220};
enum { MARKER = 24 };   // the marker's side, pixels
static cog_legacy_node marker, keys_prompt, keys_counts, keys_down;
static cog_vec2 marker_at;   // from the field's centre
static unsigned presses, releases;
static bool typing;          // text input is on

static void read_keys(void) {
    show(keys_prompt, "move the marker with %s %s %s %s, the keys at W A S D", cog_key_get_label(COG_KEY_W),
         cog_key_get_label(COG_KEY_A), cog_key_get_label(COG_KEY_S), cog_key_get_label(COG_KEY_D));

    char down[200] = "";
    for (cog_key key = COG_KEY_UNKNOWN + 1; key < COG_KEY_COUNT; key++) {
        presses += cog_is_key_pressed(key);
        releases += cog_is_key_released(key);
        if (cog_is_key_down(key)) list_add(down, sizeof down, cog_key_get_label(key));
    }
    show(keys_counts, "presses %u, releases %u", presses, releases);
    show(keys_down, "down: %s", *down ? down : "none");

    if (typing) return;
    const float speed = 240.0f / RATE;   // pixels per update
    cog_vec2 step = {(float)(cog_is_key_down(COG_KEY_D) - cog_is_key_down(COG_KEY_A)) * speed,
                     (float)(cog_is_key_down(COG_KEY_W) - cog_is_key_down(COG_KEY_S)) * speed};
    float x_max = (field_size.x - MARKER) / 2, y_max = (field_size.y - MARKER) / 2;
    marker_at.x = cog_clamp(marker_at.x + step.x, -x_max, x_max);
    marker_at.y = cog_clamp(marker_at.y + step.y, -y_max, y_max);
    cog_legacy_node_set_position(marker, (cog_vec3){field_centre.x + marker_at.x, field_centre.y + marker_at.y, 1});
}

// ---- text

static cog_legacy_node text_prompt, text_line;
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
    cog_size window = cog_get_window_size();
    uint32_t count;
    const cog_touch *touches = cog_get_touches(&count);
    for (uint32_t i = 0; i < count; i++) {
        if (!touches[i].pressed) continue;
        float x = touches[i].position.x - window.w / 2.0f, y = window.h / 2.0f - touches[i].position.y;
        if (x >= left_column_x && x <= 0 && y <= text_top && y >= text_top - 2 * LINE) return true;
    }
    return false;
}

static void read_text(void) {
    if (cog_is_key_pressed(COG_KEY_ENTER) || cog_is_key_pressed(COG_KEY_KP_ENTER) || text_lines_tapped()) {
        typing = !typing;
        cog_set_text_input_enabled(typing);
        cog_log(COG_LOG_INFO, "text input %s", typing ? "on" : "off");
    }
    if (typing) {
        append_typed(cog_get_text_input());
        if (cog_is_key_pressed(COG_KEY_BACKSPACE) || cog_is_key_repeated(COG_KEY_BACKSPACE)) delete_typed();
    }
    show(text_prompt, typing ? "text input on: type, Backspace deletes, Enter or a tap here stops"
                             : "text input off: Enter or a tap here turns it on");
    show(text_line, "> %s%s", typed, typing ? "_" : "");
}

// ---- the mouse: the pointer

static const cog_vec2 dial_centre = {420, -40};
static cog_legacy_node pointer, mouse_position, mouse_presses, mouse_wheel, mouse_lock;
static const char *const button_names[COG_MOUSE_BUTTON_COUNT] = {"left", "right", "middle", "back", "forward"};
static unsigned button_presses[COG_MOUSE_BUTTON_COUNT];
static cog_vec2 wheel_last, wheel_total;
static float pointer_angle;   // radians, counter-clockwise from the right

static void read_mouse(void) {
    char down[64] = "", counts[128] = "";
    for (cog_mouse_button button = 0; button < COG_MOUSE_BUTTON_COUNT; button++) {
        button_presses[button] += cog_is_mouse_button_pressed(button);
        if (cog_is_mouse_button_down(button)) list_add(down, sizeof down, button_names[button]);
        char count[32];
        snprintf(count, sizeof count, "%s %u", button_names[button], button_presses[button]);
        list_add(counts, sizeof counts, count);
    }
    cog_vec2 position = cog_get_mouse_position();
    show(mouse_position, "at (%.0f, %.0f), down: %s", position.x, position.y, *down ? down : "none");
    show(mouse_presses, "presses: %s", counts);

    cog_vec2 wheel = cog_get_mouse_wheel();
    if (wheel.x != 0 || wheel.y != 0) {
        wheel_last = wheel;
        wheel_total = cog_vec2_add(wheel_total, wheel);
    }
    show(mouse_wheel, "wheel: last (%.2f, %.2f), total (%.2f, %.2f) notches", wheel_last.x, wheel_last.y,
         wheel_total.x, wheel_total.y);

    // The lock is asked for here and holds from a later frame, while the window has focus.
    bool locked = cog_is_cursor_locked();
    if (!locked && cog_is_mouse_button_pressed(COG_MOUSE_LEFT)) cog_set_cursor_locked(true);
    if (cog_is_key_pressed(COG_KEY_ESCAPE)) cog_set_cursor_locked(false);
    if (locked) {
        cog_vec2 delta = cog_get_mouse_delta();
        pointer_angle -= (delta.x + delta.y) * 0.01f;   // right or down turns it clockwise
        cog_legacy_node_set_rotation(pointer, cog_quat_from_axis_angle((cog_vec3){0, 0, 1}, pointer_angle));
    }
    show(mouse_lock, locked ? "cursor locked: move the mouse to turn the pointer, Escape unlocks it"
                            : "cursor free: click to lock it");
}

// ---- touches

static cog_legacy_node touch_line;

static void read_touches(void) {
    uint32_t count;
    const cog_touch *touches = cog_get_touches(&count);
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

static cog_legacy_node pad_lines[COG_GAMEPAD_COUNT], pad_event;

static const char *pad_name(uint32_t slot) {
    const char *name = cog_gamepad_get_name(slot);
    return *name ? name : "(unnamed)";
}

static void read_gamepads(void) {
    static const char *const faces[] = {"south", "east", "west", "north"};
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (!cog_is_gamepad_connected(slot)) {
            show(pad_lines[slot], "%u  empty", slot);
            continue;
        }
        char down[40] = "";
        for (cog_gamepad_button face = COG_GAMEPAD_SOUTH; face <= COG_GAMEPAD_NORTH; face++)
            if (cog_is_gamepad_button_down(slot, face)) list_add(down, sizeof down, faces[face]);
        if (cog_is_gamepad_button_pressed(slot, COG_GAMEPAD_SOUTH)) cog_gamepad_rumble(slot, 0.5f, 0.5f, 0.25f);
        show(pad_lines[slot], "%u  %-24.24s  L %+.2f %+.2f  R %+.2f %+.2f  LT %.2f  RT %.2f  %s", slot,
             pad_name(slot),
             cog_gamepad_get_axis(slot, COG_GAMEPAD_LEFT_X), cog_gamepad_get_axis(slot, COG_GAMEPAD_LEFT_Y),
             cog_gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_X), cog_gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_Y),
             cog_gamepad_get_axis(slot, COG_GAMEPAD_LEFT_TRIGGER), cog_gamepad_get_axis(slot, COG_GAMEPAD_RIGHT_TRIGGER),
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
    cog_log(COG_LOG_INFO, "gamepad %s", event);
    show(pad_event, "last event: %s", event);
}

// ---- focus

static cog_legacy_node focus_line;

static void on_focus(void *, bool focused) {
    cog_log(COG_LOG_INFO, focused ? "focus gained" : "focus lost: everything held is released");
    show(focus_line, focused ? "focus gained" : "focus lost: every key, button and finger held was released");
}

// ---- the update and the scene

static void update(void *) {
    read_text();   // first, so the Enter that turns typing on holds the marker in the same update
    read_keys();
    read_mouse();
    read_touches();
    read_gamepads();
}

// A heading at x, y.
static void heading(float x, float y, const char *text) {
    show(line_at(x, y, heading_color), "%s", text);
}

int main(void) {
    cog_set_window_title("cog: input");
    cog_set_window_size((cog_size){1280, 720});
    cog_set_update_rate(RATE, 0);

    // One unit is one pixel, the origin at the window's centre, +Y up.
    scene = cog_scene_create(cog_world_create());
    cog_legacy_node_set_camera(cog_legacy_node_create(scene, (cog_legacy_node){}),
                        &(cog_camera){.projection = COG_CAMERA_ORTHOGRAPHIC, .clear_color = background});
    font = cog_gfx_font_get("cog:fonts/default");

    memset(square_pixels, 255, sizeof square_pixels);
    cog_gfx_atlas atlas = cog_gfx_atlas_create(cog_new_resource_id(), &(cog_gfx_atlas_desc){
        .format = COG_GFX_FORMAT_RGBA8_SRGB, .filter = COG_GFX_FILTER_NEAREST});
    centred = cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(square_pixels), (cog_size){SQUARE, SQUARE},
                                   nullptr);   // copied
    from_left = cog_gfx_atlas_insert(cog_new_resource_id(), atlas, COG_BYTES(square_pixels),
                                     (cog_size){SQUARE, SQUARE}, &(cog_gfx_sprite_desc){.pivot = {-0.5f, 0}});

    // The left column, a heading and the lines under it for each device.
    const float x = left_column_x, indent = x + 20, gap = LINE + 12;
    float y = 340;
    heading(x, y, "Keys");
    keys_prompt = line_at(indent, y -= LINE, white);
    keys_counts = line_at(indent, y -= LINE, white);
    keys_down = line_at(indent, y -= LINE, white);
    heading(x, y -= gap, "Text");
    text_top = y -= LINE;
    text_prompt = line_at(indent, y, white);
    text_line = line_at(indent, y -= LINE, field_color);
    heading(x, y -= gap, "Mouse");
    mouse_position = line_at(indent, y -= LINE, white);
    mouse_presses = line_at(indent, y -= LINE, white);
    mouse_wheel = line_at(indent, y -= LINE, white);
    mouse_lock = line_at(indent, y -= LINE, white);
    heading(x, y -= gap, "Touches");
    touch_line = line_at(indent, y -= LINE, white);
    heading(x, y -= gap, "Focus");
    focus_line = line_at(indent, y -= LINE, white);
    show(focus_line, "switch to another app while holding something");

    // Gamepads across the bottom.
    heading(x, y -= gap, "Gamepads");
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) pad_lines[slot] = line_at(indent, y -= LINE, white);
    pad_event = line_at(indent, y -= LINE, white);
    show(pad_event, "last event: none");

    // The marker's field and the pointer's dial on the right.
    square_at(centred, field_size, dim, field_centre.x, field_centre.y, 0);
    marker = square_at(centred, (cog_vec2){MARKER, MARKER}, heading_color, field_centre.x, field_centre.y, 1);
    square_at(centred, (cog_vec2){180, 180}, dim, dial_centre.x, dial_centre.y, 0);
    pointer = square_at(from_left, (cog_vec2){80, 6}, field_color, dial_centre.x, dial_centre.y, 1);
    square_at(centred, (cog_vec2){14, 14}, white, dial_centre.x, dial_centre.y, 2);

    cog_on_gamepad_connect(on_gamepad_connect, nullptr);
    cog_on_window_focus(on_focus, nullptr);
    cog_on_gfx_lost(on_gfx_lost, nullptr);
    cog_on_update(update, nullptr);
    cog_run();
    return 0;
}
