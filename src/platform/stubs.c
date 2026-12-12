// platform's functions as stubs: each does nothing and returns its zero value until its ticket implements it,
// moving it out of this file.

#include "core/core.h"
#include "cog_test.h"

// Main loop
void cog_run(void) {}
void cog_quit(void) {}
void cog_on_update(cog_update_fn, void *) {}
void cog_on_render(cog_render_fn, void *) {}
void cog_set_update_rate(float, float) {}

// Window
void cog_set_window_title(const char *) {}
void cog_set_window_size(cog_size) {}
void cog_set_window_min_size(cog_size) {}
void cog_set_window_resizable(bool) {}
void cog_set_window_fullscreen(bool) {}
void cog_set_window_orientation(cog_orientation) {}
bool cog_is_window_created(void) { return false; }
cog_size cog_get_window_size(void) { return (cog_size){}; }
bool cog_is_window_fullscreen(void) { return false; }
cog_rect cog_get_window_safe_area(void) { return (cog_rect){}; }
void cog_set_cursor(cog_cursor) {}
void cog_set_cursor_visible(bool) {}
void cog_set_cursor_locked(bool) {}
bool cog_is_cursor_locked(void) { return false; }
cog_size cog_get_display_size(void) { return (cog_size){}; }
float cog_get_display_refresh_rate(void) { return 0; }

// Window events and lifecycle
void cog_on_window_close(cog_event_fn, void *) {}
void cog_on_window_resize(cog_window_resize_fn, void *) {}
void cog_on_window_focus(cog_window_focus_fn, void *) {}
void cog_on_app_suspend(cog_event_fn, void *) {}
void cog_on_app_resume(cog_event_fn, void *) {}
void cog_on_app_low_memory(cog_event_fn, void *) {}
bool cog_has_window_focus(void) { return false; }
bool cog_is_window_minimized(void) { return false; }
float cog_get_window_scale(void) { return 0; }

// Input
bool cog_is_key_down(cog_key) { return false; }
bool cog_is_key_pressed(cog_key) { return false; }
bool cog_is_key_released(cog_key) { return false; }
bool cog_is_key_repeated(cog_key) { return false; }
const char *cog_key_get_label(cog_key) { return ""; }
void cog_set_text_input_enabled(bool) {}
const char *cog_get_text_input(void) { return ""; }
bool cog_is_mouse_button_down(cog_mouse_button) { return false; }
bool cog_is_mouse_button_pressed(cog_mouse_button) { return false; }
bool cog_is_mouse_button_released(cog_mouse_button) { return false; }
cog_vec2 cog_get_mouse_position(void) { return (cog_vec2){}; }
cog_vec2 cog_get_mouse_delta(void) { return (cog_vec2){}; }
cog_vec2 cog_get_mouse_wheel(void) { return (cog_vec2){}; }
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

// Platform info
cog_platform_info cog_get_platform_info(void) { return (cog_platform_info){}; }

// Device
void cog_open_url(const char *) {}
void cog_set_keep_awake(bool) {}
void cog_vibrate(float, float) {}

// File systems
void cog_fs_complete_read(cog_fs_request, cog_fs_result, cog_bytes) {}
void cog_fs_complete_stat(cog_fs_request, cog_fs_result, cog_fs_entry) {}
void cog_fs_complete_list(cog_fs_request, cog_fs_result, const cog_fs_entry *, uint32_t) {}
void cog_fs_complete(cog_fs_request, cog_fs_result) {}
cog_fs cog_fs_create_disk(const char *) { return (cog_fs){}; }
cog_fs cog_fs_create_memory(cog_bytes) { return (cog_fs){}; }
cog_fs cog_fs_create_pack(const char *) { return (cog_fs){}; }
cog_fs cog_fs_create(const cog_fs_reader *, void *) { return (cog_fs){}; }
void cog_fs_destroy(cog_fs) {}
cog_fs_rw cog_fs_rw_create_disk(const char *, const char *) { return (cog_fs_rw){}; }
cog_fs_rw cog_fs_rw_create(const cog_fs_writer *, void *) { return (cog_fs_rw){}; }
void cog_fs_rw_destroy(cog_fs_rw) {}
void cog_fs_mount_read_only(cog_fs, const char *, int32_t) {}
cog_fs cog_fs_get_default(void) { return (cog_fs){}; }
void cog_fs_mount_read_write(cog_fs_rw, const char *, int32_t) {}
void cog_fs_unmount(cog_fs) {}
void cog_fs_rw_unmount(cog_fs_rw) {}

// Files
cog_file cog_file_read(const char *) { return (cog_file){}; }
cog_file cog_file_stat(const char *) { return (cog_file){}; }
cog_file cog_file_list(const char *) { return (cog_file){}; }
cog_file cog_file_write(const char *, cog_bytes) { return (cog_file){}; }
cog_file cog_file_remove(const char *) { return (cog_file){}; }
cog_file_state cog_file_poll(cog_file) { return 0; }
void cog_resource_read(cog_resource, const char *, cog_resource_read_fn, void *) {}
cog_bytes cog_file_get_data(cog_file) { return (cog_bytes){}; }
cog_fs_entry cog_file_get_info(cog_file) { return (cog_fs_entry){}; }
const cog_fs_entry *cog_file_get_entries(cog_file, uint32_t *) { return NULL; }
void cog_file_close(cog_file) {}

// Tests
int cog_test_run(const cog_test_desc *, cog_test_fn, void *) { return 0; }
bool cog_test_step(void) { return false; }
void cog_test_lose_device(void) {}
void cog_test_key_down(cog_key) {}
void cog_test_key_up(cog_key) {}
void cog_test_text(const char *) {}
void cog_test_mouse_move(cog_vec2) {}
void cog_test_mouse_button_down(cog_mouse_button) {}
void cog_test_mouse_button_up(cog_mouse_button) {}
void cog_test_mouse_wheel(cog_vec2) {}
void cog_test_touch_down(uint64_t, cog_vec2) {}
void cog_test_touch_move(uint64_t, cog_vec2) {}
void cog_test_touch_up(uint64_t) {}
void cog_test_gamepad_connect(uint32_t) {}
void cog_test_gamepad_disconnect(uint32_t) {}
void cog_test_gamepad_button_down(uint32_t, cog_gamepad_button) {}
void cog_test_gamepad_button_up(uint32_t, cog_gamepad_button) {}
void cog_test_gamepad_axis(uint32_t, cog_gamepad_axis, float) {}
void cog_test_window_resize(cog_size) {}
void cog_test_window_focus(bool) {}
void cog_test_window_close(void) {}
void cog_test_window_minimize(bool) {}
void cog_test_window_scale(float) {}
void cog_test_window_safe_area(cog_rect) {}
void cog_test_app_suspend(void) {}
void cog_test_app_resume(void) {}
void cog_test_app_low_memory(void) {}
uint32_t cog_test_audio_render(float *, uint32_t) { return 0; }
