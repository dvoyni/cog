// cog_run on Windows: the main loop on the main thread, windowless until the first window setter, then each frame's
// first step handing the window procedure the thread's messages without waiting; and cog_test_run, whose steps the test
// paces (api.md, Main loop, Tests; architecture.md, Main loop, Window, Platform code and Testing).
//
// A frame that presents is paced by gfx's FIFO presents, which wait for the display while the window shows. A frame
// that presents nothing, windowless, minimised or while an update runs, sleeps until the next has something to do, as
// cog_loop_sleep does.
//
// The display is the primary monitor's until the window opens, then the one holding the window.
//
// cog_test_run opens a windowed test's window before the body, shown without being activated, so the keyboard stays
// with the window in front. An offscreen test's target makes no window.

#include "core/api.h"
#include "platform/builtin/platform.h"
#include "platform/builtin/windows/win32.h"
#include "cog.h"

// The surface's present, gfx's or the one a test put in place, and whether the frame running called it.
static void (*surface_present)(void);
static bool presented;

static void present(void) {
    presented = true;
    surface_present();
}

// The surface's size, the window's or a test's target's: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// Opens the window, a game's or a test run's, with gfx's device and surface unless a test put its own surface in place:
// NULL, or why it could not.
static const char *open_window_for(const cog_window_changes *changes, bool for_test) {
    const char *reason = cog_windows_open_window(changes, for_test);
    if (reason) return reason;
    cog_loop_open_window(&(cog_gfx_window){
        .hwnd = cog_windows_window(), .hinstance = GetModuleHandleW(nullptr), .pixels = reported_pixels});
    return nullptr;
}

static const char *open_window(const cog_window_changes *changes) {
    return open_window_for(changes, false);
}

static const char *open_test_window(const cog_window_changes *changes) {
    return open_window_for(changes, true);
}

// Step 1: low memory asked for, the window opened if a setter asked for it, the changes asked applied, the messages
// waiting handed to the window procedure, and the gamepads read, window or not.
static void begin_frame(void) {
    cog_system_poll_low_memory();
    cog_window_begin_frame(open_window, cog_windows_apply_window_changes);
    if (cog_window_is_open()) cog_windows_pump_messages();
    cog_windows_read_gamepads();
}

// An offscreen test's step 1: low memory asked for, and the gamepads a test started read.
static void begin_offscreen_frame(void) {
    cog_system_poll_low_memory();
    cog_windows_read_gamepads();
}

// The hooks of the window and its surface, but those a test put in place, the present counted, and the layout's labels.
static void use_window_hooks(void) {
    cog_windows_read_labels();
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_window;
    surface_present = cog_hooks.present ? cog_hooks.present : cog_loop_present_window;
    cog_hooks.present = present;
}

// Ends the loop: the last update waited for, what the engine held let go, the gamepads stopped, and the window closed
// if it opened.
static void end_loop(void) {
    cog_loop_stop();
    cog_device_stop();
    cog_windows_gamepads_stop();
    if (cog_window_is_open()) cog_windows_close_window_now();
}

void platform_run(void) {
    use_window_hooks();
    cog_windows_report_display();
    cog_loop_start();
    cog_device_start();
    cog_windows_gamepads_start();
    while (true) {
        presented = false;
        if (!cog_loop_frame()) break;
        if (!presented) cog_loop_sleep();
    }
    end_loop();
}

int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (desc.offscreen) {
        // The offscreen target and a begin_frame that opens no window, unless a test put its own in place.
        if (!cog_hooks.begin_frame) cog_hooks.begin_frame = begin_offscreen_frame;
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_loop_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_loop_present_offscreen;
        cog_loop_start();
        cog_device_start();
        cog_loop_open_offscreen(reported_pixels);
    } else {
        use_window_hooks();
        cog_loop_start();
        cog_device_start();
        platform_set_window_size(desc.size);
        cog_window_begin_frame(open_test_window, cog_windows_apply_window_changes);
    }
    int code = cog_test_body(body, payload);
    end_loop();
    return code;
}
