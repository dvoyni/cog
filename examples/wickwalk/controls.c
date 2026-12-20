// Wickwalk's controls: the keys and the mouse, the gamepads and the touch controls, each read into what the player
// asks of an update (game.h), and named in the help and the messages by the input last used, a gamepad's buttons by
// what its maker prints on them.

#include "game.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

const cog_color button_color = {255, 214, 110, 255};

// ---- the names of a gamepad's buttons

// What a maker prints on the buttons the game uses: the face buttons by position, and start.
typedef struct button_names {
    const char *south, *east, *west, *start;
} button_names;

static const button_names xbox_names = {"A", "B", "X", "Menu"}, playstation_names = {"Cross", "Circle", "Square",
                                                                                     "Options"},
                          nintendo_names = {"B", "A", "Y", "+"};

// Whether name holds word, ignoring case.
static bool name_holds(const char *name, const char *word) {
    size_t length = strlen(word);
    for (; *name; name++) {
        size_t i = 0;
        while (i < length && tolower((unsigned char)name[i]) == tolower((unsigned char)word[i])) i++;
        if (i == length) return true;
    }
    return false;
}

// The button names of the gamepad last used, by its device's name: Xbox's for one the name does not place.
static const button_names *gamepad_names(void) {
    const char *name = platform_api->gamepad_get_name((uint32_t)game.gamepad);
    static const char *const playstation[] = {"PlayStation", "DualShock", "DualSense", "Sony", "PS3", "PS4", "PS5"};
    static const char *const nintendo[] = {"Nintendo", "Switch", "Joy-Con", "Pro Controller"};
    for (size_t i = 0; i < sizeof playstation / sizeof playstation[0]; i++)
        if (name_holds(name, playstation[i])) return &playstation_names;
    for (size_t i = 0; i < sizeof nintendo / sizeof nintendo[0]; i++)
        if (name_holds(name, nintendo[i])) return &nintendo_names;
    return &xbox_names;
}

const char *controls_help(void) {
    static char line[sizeof game.controls_line];
    switch (game.input) {
    case INPUT_KEYS:
        return controls_text;
    case INPUT_GAMEPAD: {
        const button_names *buttons = gamepad_names();
        snprintf(line, sizeof line, "Stick/D-pad: walk  %s: throw spark  %s: pause", buttons->south, buttons->start);
        return line;
    }
    case INPUT_TOUCH:
        return "Left stick: walk  Right button: throw spark";
    }
    return controls_text;
}

const char *controls_list(void) {
    static char list[sizeof game.menus.controls_list];
    switch (game.input) {
    case INPUT_KEYS:
        return "WASD or arrows: walk\nClick: throw spark\nEsc or P: pause\nH: hitboxes\nF11 or Alt+Enter: fullscreen";
    case INPUT_GAMEPAD: {
        const button_names *buttons = gamepad_names();
        snprintf(list, sizeof list, "Stick or D-pad: walk\n%s: throw spark\n%s: pause\n%s: back", buttons->south,
                 buttons->start, buttons->east);
        return list;
    }
    case INPUT_TOUCH:
        return "Left stick: walk\nRight button: throw spark";
    }
    return "";
}

const char *controls_close_message(void) {
    static char message[sizeof game.message_line];
    switch (game.input) {
    case INPUT_KEYS:
        return "Save before quitting?\nY: save  N: don't  Esc: play on";
    case INPUT_GAMEPAD: {
        const button_names *buttons = gamepad_names();
        snprintf(message, sizeof message, "Save before quitting?\n%s: save  %s: don't  %s: play on", buttons->south,
                 buttons->west, buttons->east);
        return message;
    }
    case INPUT_TOUCH:
        return "Save before quitting?\nTap left: save  right: play on";
    }
    return "Save before quitting?";
}

// ---- the touch controls

// Records into buffer an entity outside the stage drawing sprite, shown or hidden: each control is placed in window
// pixels, which the sprites' camera shows one to a unit, and drawn at the zoom as it is fitted. Outside the tree, it
// draws after every node.
static cog_entity control_entity(cog_command_buffer buffer, const char *sprite, bool shown) {
    cog_transform transform = {{0, 0, 0}, cog_quat_identity(), {1, 1, 1}};
    cog_sprite drawn = {gfx_api->sprite_get(sprite), {0, 0}, {255, 255, 255, 255}};
    cog_visibility visibility = {shown, LAYER_SPRITES};
    cog_entity entity;
    ecs_api->command_buffer_create_entities(
        buffer, 1,
        (const cog_component[]){scene_api->transform_component(), scene_api->sprite_component(), scene_api->visibility_component()},
        (const void *const[]){&transform, &drawn, &visibility}, 3, &entity);
    return entity;
}

void controls_show_touch(bool shown) {
    game.touch.shown = shown;
    const cog_entity controls[] = {game.touch.stick, game.touch.knob, game.touch.button};
    for (size_t i = 0; i < sizeof controls / sizeof controls[0]; i++) {
        cog_visibility *visibility = ecs_api->entity_write(game.world, controls[i], scene_api->visibility_component());
        visibility->visible = shown;
    }
}

void controls_create(cog_command_buffer buffer) {
    cog_platform platform = platform_api->get_platform_info().platform;
    game.touch.shown = platform == COG_PLATFORM_IOS || platform == COG_PLATFORM_ANDROID;
    game.touch.stick = control_entity(buffer, "art/stick", game.touch.shown);
    game.touch.knob = control_entity(buffer, "art/knob", game.touch.shown);
    game.touch.button = control_entity(buffer, "art/button", game.touch.shown);
}

// Draws a control's sprite at scale window pixels an art pixel, its art art_pixels square.
static void size_control(cog_entity control, float art_pixels, float scale) {
    cog_sprite *sprite = ecs_api->entity_write(game.world, control, scene_api->sprite_component());
    sprite->size = (cog_vec2){art_pixels * scale, art_pixels * scale};
}

// Places a control's middle at a window pixel, rounded to a whole one so its art pixels stay crisp.
static void place_control(cog_entity control, cog_vec2 pixel) {
    cog_size window = platform_api->get_window_size();
    cog_transform *transform = ecs_api->entity_write(game.world, control, scene_api->transform_component());
    transform->position = (cog_vec3){roundf(pixel.x) - (float)window.w / 2, (float)window.h / 2 - roundf(pixel.y), 0};
}

// The stick's knob, where its finger drags it: within the stick, by the way it walks.
static void place_knob(cog_vec2 way) {
    touch_controls *on_screen = &game.touch;
    float reach = on_screen->radius / 2;
    cog_vec2 middle = on_screen->stick_at;
    place_control(on_screen->knob, (cog_vec2){middle.x + way.x * reach, middle.y - way.y * reach});
}

// Places the controls in the lower corners of the safe area, again whenever it, the window's size or the zoom changes.
static void fit_touch_controls(void) {
    touch_controls *on_screen = &game.touch;
    cog_rect area = platform_api->get_window_safe_area();
    cog_size window = platform_api->get_window_size();
    if (!memcmp(&area, &on_screen->fitted_area, sizeof area) && window.w == on_screen->fitted_size.w &&
        window.h == on_screen->fitted_size.h && game.zoom == on_screen->fitted_zoom)
        return;
    on_screen->fitted_area = area;
    on_screen->fitted_size = window;
    on_screen->fitted_zoom = game.zoom;
    float scale = (float)(CONTROL_SCALE * game.zoom), margin = CONTROL_MARGIN * scale;
    on_screen->radius = CONTROL_PIXELS / 2 * scale;
    float y = area.y + area.h - margin - on_screen->radius;
    on_screen->stick_at = (cog_vec2){area.x + margin + on_screen->radius, y};
    on_screen->button_at = (cog_vec2){area.x + area.w - margin - on_screen->radius, y};
    size_control(on_screen->stick, CONTROL_PIXELS, scale);
    size_control(on_screen->knob, CONTROL_PIXELS / 2, scale);
    size_control(on_screen->button, CONTROL_PIXELS, scale);
    place_control(on_screen->stick, on_screen->stick_at);
    place_control(on_screen->button, on_screen->button_at);
    place_knob((cog_vec2){0, 0});
}

// Whether a finger at pixel takes the control whose middle is at.
static bool reaches(cog_vec2 pixel, cog_vec2 at) {
    return cog_vec2_length(cog_vec2_sub(pixel, at)) <= CONTROL_REACH * game.touch.radius;
}

// The stick's way, from its finger's place: a unit vector, +Y up, or {0, 0} within the dead zone.
static cog_vec2 stick_way(cog_vec2 pixel) {
    cog_vec2 offset = cog_vec2_scale(cog_vec2_sub(pixel, game.touch.stick_at), 1 / game.touch.radius);
    offset.y = -offset.y;
    return cog_vec2_length(offset) < STICK_DEAD_ZONE ? (cog_vec2){0, 0} : cog_vec2_normalize(offset);
}

// Reads the fingers by their ids: the stick's and the button's, the taps that answer the close prompt, and three
// fingers down at once. Over a menu a finger is the mouse's, and takes no control.
static void read_touches(controls *c) {
    touch_controls *on_screen = &game.touch;
    uint32_t count;
    const cog_touch *touches = platform_api->get_touches(&count);
    uint32_t fingers = 0;
    bool pressed = false;
    for (uint32_t i = 0; i < count; i++) {
        fingers += touches[i].pressed || !touches[i].released;
        pressed |= touches[i].pressed;
    }
    if (pressed) {
        game.input = INPUT_TOUCH;
        if (!on_screen->shown) controls_show_touch(true);
    }
    if (pressed && fingers >= LOSS_FINGERS) {
        c->lose_device = true;
        on_screen->stick_held = on_screen->button_held = false;
    }
    cog_vec2 way = {0, 0};
    for (uint32_t i = 0; i < count && !c->lose_device; i++) {
        const cog_touch *touch = &touches[i];
        if (touch->pressed) {
            if (game.closing) {
                bool left = touch->position.x < (float)platform_api->get_window_size().w / 2;
                c->save |= left;
                c->back |= !left;
            } else if (game.menu != MENU_NONE) {
                continue;
            } else if (!on_screen->stick_held && reaches(touch->position, on_screen->stick_at)) {
                on_screen->stick_held = true;
                on_screen->stick_finger = touch->id;
            } else if (!on_screen->button_held && reaches(touch->position, on_screen->button_at)) {
                on_screen->button_held = true;
                on_screen->button_finger = touch->id;
                c->act = true;
            }
        }
        if (on_screen->stick_held && touch->id == on_screen->stick_finger) {
            if (touch->released) on_screen->stick_held = false;
            else way = stick_way(touch->position);
        }
        if (on_screen->button_held && touch->id == on_screen->button_finger && touch->released)
            on_screen->button_held = false;
    }
    if (on_screen->shown) place_knob(way);
    c->way = cog_vec2_add(c->way, way);
}

// ---- the gamepads and the keys

// Reads every gamepad: the left stick past its dead zone or the D-pad walks, and the buttons by their use.
static void read_gamepads(controls *c) {
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++) {
        if (!platform_api->is_gamepad_connected(slot)) continue;
        cog_vec2 stick = {platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_X),
                          -platform_api->gamepad_get_axis(slot, COG_GAMEPAD_LEFT_Y)};
        bool tilted = cog_vec2_length(stick) >= STICK_DEAD_ZONE;
        cog_vec2 dpad = {
            (float)platform_api->is_gamepad_button_down(slot, COG_GAMEPAD_DPAD_RIGHT) -
                (float)platform_api->is_gamepad_button_down(slot, COG_GAMEPAD_DPAD_LEFT),
            (float)platform_api->is_gamepad_button_down(slot, COG_GAMEPAD_DPAD_UP) -
                (float)platform_api->is_gamepad_button_down(slot, COG_GAMEPAD_DPAD_DOWN),
        };
        if (tilted) c->way = cog_vec2_add(c->way, stick);
        c->way = cog_vec2_add(c->way, dpad);
        bool south = platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_SOUTH),
             east = platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_EAST),
             west = platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_WEST),
             start = platform_api->is_gamepad_button_pressed(slot, COG_GAMEPAD_START);
        if (game.closing) {
            c->save |= south;
            c->quit |= west;
            c->back |= east;
        } else {
            c->act |= south;
            c->pause |= start;
        }
        if (tilted || dpad.x || dpad.y || south || east || west || start) {
            game.input = INPUT_GAMEPAD;
            game.gamepad = (int)slot;
        }
    }
}

static bool held(cog_key key) {
    return platform_api->is_key_down(key);
}

static void read_keys(controls *c) {
    cog_vec2 way = {
        (float)(held(COG_KEY_D) || held(COG_KEY_RIGHT)) - (float)(held(COG_KEY_A) || held(COG_KEY_LEFT)),
        (float)(held(COG_KEY_W) || held(COG_KEY_UP)) - (float)(held(COG_KEY_S) || held(COG_KEY_DOWN)),
    };
    bool click = platform_api->is_mouse_button_pressed(COG_MOUSE_LEFT);
    bool escape = platform_api->is_key_pressed(COG_KEY_ESCAPE) || platform_api->is_key_pressed(COG_KEY_P);
    c->way = cog_vec2_add(c->way, way);
    if (game.closing) {
        // Alt+Enter toggles fullscreen, and answers nothing.
        bool alt = held(COG_KEY_LEFT_ALT) || held(COG_KEY_RIGHT_ALT);
        c->save |= platform_api->is_key_pressed(COG_KEY_Y) || (platform_api->is_key_pressed(COG_KEY_ENTER) && !alt);
        c->quit |= platform_api->is_key_pressed(COG_KEY_N);
        c->back |= escape;
    } else {
        c->pause |= escape;
        if (click && !ui_api->is_pointer_taken(game.ui)) {
            c->act = c->aimed = true;
            c->target = platform_api->get_mouse_position();
        }
    }
    c->lose_device |= platform_api->is_key_pressed(LOSS_KEY);
    if (way.x || way.y || click || escape || c->save || c->quit) game.input = INPUT_KEYS;
}

controls controls_read(void) {
    fit_touch_controls();
    controls c = {};
    read_keys(&c);
    read_gamepads(&c);
    // What ui read this update is the menus', though it still says which input was used last.
    if (ui_api->is_navigation_taken(game.ui)) c = (controls){.lose_device = c.lose_device};
    read_touches(&c);
    if (c.way.x || c.way.y) c.way = cog_vec2_normalize(c.way);
    return c;
}

void controls_feel_hit(void) {
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        if (platform_api->is_gamepad_connected(slot)) platform_api->gamepad_rumble(slot, 0.8f, 0.4f, 0.25f);
    platform_api->vibrate(0.6f, 0.15f);
}
