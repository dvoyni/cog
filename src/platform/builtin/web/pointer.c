// The mouse, the wheel and touch on the web (architecture.md, Input): cog.js hears the canvas's pointer and wheel events
// from the window's opening on, and hands each to these, already in window pixels and notches, onto the shared
// snapshot. A touch pointer's id names its finger while it is down, so the shared touches give each finger an id of
// their own, never reused, and the first finger drives the mouse.

#include "platform/builtin/platform.h"
#include "cog.h"

// cog.js's: from now until the game stops, hands the canvas's pointer and wheel events to the exports below.
[[clang::import_module("cog"), clang::import_name("watch_canvas_pointer")]] void cog_web_watch_canvas_pointer(void);

// Called from window.c, so a static link brings the exports below with the window.
void cog_web_watch_pointer(void) {
    cog_web_watch_canvas_pointer();
}

// The mouse at (x, y), moved by (dx, dy); locked, the pointer lock holds it and the position stays.
[[clang::export_name("cog_web_mouse_moved")]] void cog_web_mouse_moved(float x, float y, float dx, float dy,
                                                                       bool locked) {
    if (locked) cog_input_mouse_delta((cog_vec2){dx, dy});
    else cog_input_mouse_motion((cog_vec2){x, y}, (cog_vec2){dx, dy});
}

[[clang::export_name("cog_web_mouse_button")]] void cog_web_mouse_button(int32_t button, bool down) {
    if (button >= 0 && button < COG_MOUSE_BUTTON_COUNT) cog_input_mouse_button((cog_mouse_button)button, down);
}

// Notches (x, y), precise where the delta was in pixels.
[[clang::export_name("cog_web_mouse_wheel")]] void cog_web_mouse_wheel(float x, float y, bool precise) {
    cog_input_mouse_wheel((cog_vec2){x, y}, precise);
}

// A touch pointer by its pointerId, at (x, y).
[[clang::export_name("cog_web_touch_down")]] void cog_web_touch_down(int32_t id, float x, float y) {
    cog_input_touch_down((uint32_t)id, (cog_vec2){x, y});
}

[[clang::export_name("cog_web_touch_move")]] void cog_web_touch_move(int32_t id, float x, float y) {
    cog_input_touch_move((uint32_t)id, (cog_vec2){x, y});
}

[[clang::export_name("cog_web_touch_up")]] void cog_web_touch_up(int32_t id) {
    cog_input_touch_up((uint32_t)id);
}

[[clang::export_name("cog_web_touch_cancel")]] void cog_web_touch_cancel(int32_t id) {
    cog_input_touch_cancel((uint32_t)id);
}
