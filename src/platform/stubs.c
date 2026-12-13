// platform's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog_test.h"

// Window

// Window events and lifecycle
void cog_on_app_suspend(cog_event_fn, void *) {}
void cog_on_app_resume(cog_event_fn, void *) {}
void cog_on_app_low_memory(cog_event_fn, void *) {}

// Input
const char *cog_key_get_label(cog_key) { return ""; }
void cog_set_text_input_enabled(bool) {}
const cog_touch *cog_get_touches(uint32_t *) { return NULL; }
void cog_set_touch_drives_mouse(bool) {}

// File systems

// Tests
void cog_test_lose_device(void) {}
void cog_test_touch_down(uint64_t, cog_vec2) {}
void cog_test_touch_move(uint64_t, cog_vec2) {}
void cog_test_touch_up(uint64_t) {}
void cog_test_app_suspend(void) {}
void cog_test_app_resume(void) {}
void cog_test_app_low_memory(void) {}
uint32_t cog_test_audio_render(float *, uint32_t) { return 0; }
