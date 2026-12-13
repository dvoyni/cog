// cog_run on Linux: the main loop on the main thread, windowless until the first window setter, which opens the X11
// window with its Vulkan surface; and cog_test_run, whose steps the test paces (api.md, Main loop, Tests;
// architecture.md, Main loop, Window, Platform code and Testing). Until Wayland comes, the window is always X11's.
//
// A windowless run never opens a display: frames run as updates fall due, sleeping between them. Once the window is
// open, each frame first takes the server's events without waiting. A frame that presented the window's surface was
// paced by it, since the surface presents in FIFO mode, waiting for the display; one that presented nothing, as while
// minimised or while an update still runs, sleeps until the next frame has something to do, as a windowless one does.
//
// cog_run reads the gamepads at the start of each frame, windowless or not; cog_test_run starts none, since tests read
// no real gamepad.
//
// cog_test_run opens a windowed test's window before the body and waits, with no time limit, until the server has
// mapped it. An offscreen test opens no display.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"
#include "cog_test.h"

// Whether the frame running presented the window's surface through gfx: the main thread's.
static bool frame_presented;

static void present_window(void) {
    cog_gfx_present_window();
    frame_presented = true;
}

// The surface's size, the window's or a test's target's: the size reported last.
static cog_size reported_pixels(void) {
    return cog_window_reported()->size;
}

// Opens the window, with gfx's device and surface unless a test put its own surface in place: NULL, or why it could
// not.
static const char *open_window(const cog_window_changes *changes) {
    const char *reason = cog_x11_open_window(changes);
    if (reason) return reason;
    if (cog_hooks.acquire == cog_gfx_acquire_window)
        cog_gfx_open_window(&(cog_gfx_window){
            .xlib_display = cog_x11_connection(), .xlib_window = cog_x11_window(), .pixels = reported_pixels});
    return nullptr;
}

// Step 1: the gamepads read, the window opened if a setter asked for it, the changes asked applied, and the server's
// events taken.
static void begin_frame(void) {
    cog_linux_gamepads_read(); // nothing unless cog_run started them
    cog_window_begin_frame(open_window, cog_x11_apply_window_changes);
    if (cog_window_is_open()) cog_x11_read_events();
}

// The hooks of the window and its surface, but those a test put in place.
static void use_window_hooks(void) {
    cog_hooks.begin_frame = begin_frame;
    if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_window;
    if (!cog_hooks.present) cog_hooks.present = present_window;
}

// Ends the loop: the last update waited for, what the engine held let go, and the window hidden if it opened.
static void end_loop(void) {
    cog_loop_stop();
    if (cog_window_is_open()) cog_x11_close_window_now();
}

void cog_run(void) {
    use_window_hooks();
    cog_linux_gamepads_start("/dev/input");
    cog_loop_start();
    while (cog_loop_frame()) {
        if (!frame_presented) cog_loop_sleep();
        frame_presented = false;
    }
    end_loop();
    cog_linux_gamepads_stop();
}

int cog_test_run(const cog_test_desc *given, cog_test_fn body, void *payload) {
    cog_test_desc desc;
    if (!cog_test_begin(given, body, &desc)) return 1;
    if (desc.offscreen) {
        // The offscreen target, unless a test put its own in place; no begin_frame, so no window opens.
        if (!cog_hooks.acquire) cog_hooks.acquire = cog_gfx_acquire_offscreen;
        if (!cog_hooks.present) cog_hooks.present = cog_gfx_present_offscreen;
        cog_loop_start();
        if (cog_hooks.acquire == cog_gfx_acquire_offscreen) cog_gfx_open_offscreen(reported_pixels);
    } else {
        use_window_hooks();
        cog_loop_start();
        cog_set_window_size(desc.size);
        cog_window_begin_frame(open_window, cog_x11_apply_window_changes);
        cog_x11_wait_until_mapped();
    }
    int code = cog_test_body(body, payload);
    end_loop();
    return code;
}
