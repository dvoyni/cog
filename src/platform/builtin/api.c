// platform's register function and the apis it registers, its own, locale and browser, with where a log line goes
// (architecture.md, Plugins).

#include "platform/builtin/platform.h"
#include "core/builtin/core.h"
#include "cog.h"

#include <string.h>

bool platform_log_write(cog_log_level level, const char *line) {
#if defined(__ANDROID__)
    // An app writes to logcat, which shows the level as the entry's priority, the message alone; a plain executable,
    // as run through adb shell, leaves the line to the console.
    if (!cog_android_is_app()) return false;
    const char *message = strstr(line, ": ");
    message = message ? message + 2 : line;
    cog_android_log_write(level, message, strlen(message));
    return true;
#elif defined(__APPLE__) && TARGET_OS_IOS
    // The unified log, for Xcode and Console.app, beside the console, for simctl spawn and --console launches.
    cog_ios_log_write(level, line);
    return false;
#else
    (void)level;
    (void)line;
    return false;
#endif
}

static const cog_platform_api api = {
    .quit = platform_quit,
    .on_update = platform_on_update,
    .on_render = platform_on_render,
    .set_update_rate = platform_set_update_rate,
    .set_window_title = platform_set_window_title,
    .set_window_size = platform_set_window_size,
    .set_window_min_size = platform_set_window_min_size,
    .set_window_resizable = platform_set_window_resizable,
    .set_window_fullscreen = platform_set_window_fullscreen,
    .set_window_orientation = platform_set_window_orientation,
    .is_window_created = platform_is_window_created,
    .get_window_size = platform_get_window_size,
    .is_window_fullscreen = platform_is_window_fullscreen,
    .get_window_safe_area = platform_get_window_safe_area,
    .get_window_keyboard_area = platform_get_window_keyboard_area,
    .set_cursor = platform_set_cursor,
    .get_cursor = platform_get_cursor,
    .set_cursor_visible = platform_set_cursor_visible,
    .set_cursor_locked = platform_set_cursor_locked,
    .is_cursor_locked = platform_is_cursor_locked,
    .get_display_size = platform_get_display_size,
    .get_display_refresh_rate = platform_get_display_refresh_rate,
    .on_window_close = platform_on_window_close,
    .on_window_resize = platform_on_window_resize,
    .on_window_focus = platform_on_window_focus,
    .on_app_suspend = platform_on_app_suspend,
    .on_app_resume = platform_on_app_resume,
    .on_app_low_memory = platform_on_app_low_memory,
    .has_window_focus = platform_has_window_focus,
    .is_window_minimized = platform_is_window_minimized,
    .get_window_scale = platform_get_window_scale,
    .is_key_down = platform_is_key_down,
    .is_key_pressed = platform_is_key_pressed,
    .is_key_released = platform_is_key_released,
    .is_key_repeated = platform_is_key_repeated,
    .key_get_label = platform_key_get_label,
    .set_text_input = platform_set_text_input,
    .get_text_input = platform_get_text_input,
    .get_text_composition = platform_get_text_composition,
    .set_text_input_area = platform_set_text_input_area,
    .is_mouse_button_down = platform_is_mouse_button_down,
    .is_mouse_button_pressed = platform_is_mouse_button_pressed,
    .is_mouse_button_released = platform_is_mouse_button_released,
    .get_mouse_position = platform_get_mouse_position,
    .get_mouse_delta = platform_get_mouse_delta,
    .get_mouse_wheel = platform_get_mouse_wheel,
    .get_touches = platform_get_touches,
    .set_touch_drives_mouse = platform_set_touch_drives_mouse,
    .get_input_events = platform_get_input_events,
    .is_gamepad_connected = platform_is_gamepad_connected,
    .gamepad_get_name = platform_gamepad_get_name,
    .is_gamepad_button_down = platform_is_gamepad_button_down,
    .is_gamepad_button_pressed = platform_is_gamepad_button_pressed,
    .is_gamepad_button_released = platform_is_gamepad_button_released,
    .gamepad_get_axis = platform_gamepad_get_axis,
    .gamepad_rumble = platform_gamepad_rumble,
    .on_gamepad_connect = platform_on_gamepad_connect,
    .get_platform_info = platform_get_platform_info,
    .set_keep_awake = platform_set_keep_awake,
    .vibrate = platform_vibrate,
    .fs_complete_read = platform_fs_complete_read,
    .fs_complete_stat = platform_fs_complete_stat,
    .fs_complete_list = platform_fs_complete_list,
    .fs_complete = platform_fs_complete,
    .fs_create_disk = platform_fs_create_disk,
    .fs_create_memory = platform_fs_create_memory,
    .fs_create_pack = platform_fs_create_pack,
    .fs_create = platform_fs_create,
    .fs_destroy = platform_fs_destroy,
    .fs_rw_create_disk = platform_fs_rw_create_disk,
    .fs_rw_create = platform_fs_rw_create,
    .fs_rw_destroy = platform_fs_rw_destroy,
    .fs_mount_read_only = platform_fs_mount_read_only,
    .fs_get_default = platform_fs_get_default,
    .fs_mount_read_write = platform_fs_mount_read_write,
    .fs_unmount = platform_fs_unmount,
    .fs_rw_unmount = platform_fs_rw_unmount,
    .file_read = platform_file_read,
    .file_stat = platform_file_stat,
    .file_list = platform_file_list,
    .file_write = platform_file_write,
    .file_remove = platform_file_remove,
    .file_poll = platform_file_poll,
    .resource_read = core_resource_read,
    .file_get_data = platform_file_get_data,
    .file_get_info = platform_file_get_info,
    .file_get_entries = platform_file_get_entries,
    .file_close = platform_file_close,
    .test_step = platform_test_step,
    .test_lose_device = platform_test_lose_device,
    .test_key_down = platform_test_key_down,
    .test_key_up = platform_test_key_up,
    .test_text = platform_test_text,
    .test_composition = platform_test_composition,
    .test_mouse_move = platform_test_mouse_move,
    .test_mouse_button_down = platform_test_mouse_button_down,
    .test_mouse_button_up = platform_test_mouse_button_up,
    .test_mouse_wheel = platform_test_mouse_wheel,
    .test_touch_down = platform_test_touch_down,
    .test_touch_move = platform_test_touch_move,
    .test_touch_up = platform_test_touch_up,
    .test_gamepad_connect = platform_test_gamepad_connect,
    .test_gamepad_disconnect = platform_test_gamepad_disconnect,
    .test_gamepad_button_down = platform_test_gamepad_button_down,
    .test_gamepad_button_up = platform_test_gamepad_button_up,
    .test_gamepad_axis = platform_test_gamepad_axis,
    .test_window_resize = platform_test_window_resize,
    .test_window_focus = platform_test_window_focus,
    .test_window_close = platform_test_window_close,
    .test_window_minimize = platform_test_window_minimize,
    .test_window_scale = platform_test_window_scale,
    .test_window_safe_area = platform_test_window_safe_area,
    .test_window_keyboard_area = platform_test_window_keyboard_area,
    .test_app_suspend = platform_test_app_suspend,
    .test_app_resume = platform_test_app_resume,
    .test_app_low_memory = platform_test_app_low_memory,
    .loop_queue = platform_loop_queue,
    .loop_time = platform_loop_time,
    .loop_frames = platform_loop_frames,
    .clock = platform_clock,
    .window_reported_size = platform_window_reported_size,
    .size_ok = platform_size_ok,
    .event_record = platform_event_record,
    .file_path_problem = platform_file_path_problem,
    .file_path_ok = platform_file_path_ok,
    .log_write = platform_log_write,
    .test_body_ok = platform_test_body_ok,
    .run = platform_run,
    .test_run = platform_test_run,
};

static const cog_locale_api locale_api = {
    .get_language = platform_get_language,
};

static const cog_browser_api browser_api = {
    .open_url = platform_open_url,
};

// cog's platform, its language and its links, each in the place of whatever is there.
static void *construct_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_PLATFORM_API_VERSION;
    return (void *)&api;
}

static void *construct_locale_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_LOCALE_API_VERSION;
    return (void *)&locale_api;
}

static void *construct_browser_api(void *, const void *, uint32_t *out_version) {
    *out_version = COG_BROWSER_API_VERSION;
    return (void *)&browser_api;
}

void cog_platform_builtin_register(void) {
    cog_api_register(COG_PLATFORM_API, construct_api, nullptr);
    cog_api_register(COG_LOCALE_API, construct_locale_api, nullptr);
    cog_api_register(COG_BROWSER_API, construct_browser_api, nullptr);
}
