// platform's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog_test.h"

// Window
void cog_set_cursor(cog_cursor) {}
void cog_set_cursor_visible(bool) {}
void cog_set_cursor_locked(bool) {}
bool cog_is_cursor_locked(void) { return false; }
cog_size cog_get_display_size(void) { return (cog_size){}; }
float cog_get_display_refresh_rate(void) { return 0; }

// Window events and lifecycle
void cog_on_app_suspend(cog_event_fn, void *) {}
void cog_on_app_resume(cog_event_fn, void *) {}
void cog_on_app_low_memory(cog_event_fn, void *) {}

// Input
const char *cog_key_get_label(cog_key) { return ""; }
void cog_set_text_input_enabled(bool) {}
const cog_touch *cog_get_touches(uint32_t *) { return NULL; }
void cog_set_touch_drives_mouse(bool) {}
bool cog_is_gamepad_connected(uint32_t) { return false; }
const char *cog_gamepad_get_name(uint32_t) { return ""; }
bool cog_is_gamepad_button_down(uint32_t, cog_gamepad_button) { return false; }
bool cog_is_gamepad_button_pressed(uint32_t, cog_gamepad_button) { return false; }
bool cog_is_gamepad_button_released(uint32_t, cog_gamepad_button) { return false; }
float cog_gamepad_get_axis(uint32_t, cog_gamepad_axis) { return 0; }
void cog_gamepad_rumble(uint32_t, float, float, float) {}
void cog_on_gamepad_connect(cog_gamepad_fn, void *) {}

// File systems

// Tests
void cog_test_lose_device(void) {}
void cog_test_touch_down(uint64_t, cog_vec2) {}
void cog_test_touch_move(uint64_t, cog_vec2) {}
void cog_test_touch_up(uint64_t) {}
void cog_test_gamepad_connect(uint32_t) {}
void cog_test_gamepad_disconnect(uint32_t) {}
void cog_test_gamepad_button_down(uint32_t, cog_gamepad_button) {}
void cog_test_gamepad_button_up(uint32_t, cog_gamepad_button) {}
void cog_test_gamepad_axis(uint32_t, cog_gamepad_axis, float) {}
void cog_test_app_suspend(void) {}
void cog_test_app_resume(void) {}
void cog_test_app_low_memory(void) {}
uint32_t cog_test_audio_render(float *, uint32_t) { return 0; }
