// cog_run on Linux: the main loop on the main thread, windowless until the first window setter, which opens the window
// with its Vulkan surface, on Wayland or X11; and cog_test_run, whose steps the test paces (api.md, Main loop, Tests;
// architecture.md, Main loop, Window, Platform code and Testing).
//
// The window system is chosen as the window first opens (wayland.h's cog_choose_window_system): Wayland where its
// compositor has all cog asks, else X11. Where Wayland lacks something but X11 cannot open, the window is Wayland's
// anyway, paced by frame callbacks, and the reason is logged; where neither can be used, both reasons are.
//
// A windowless run opens an X display only as it starts, to report the primary monitor, closing it after: frames
// run as updates fall due, sleeping between them. Once the window is open, each frame first takes the compositor's
// or the server's events without waiting. A frame that presented the window's surface was paced by it, since the
// surface presents in FIFO mode, waiting for the display; one that presented nothing, as while minimised or while an
// update still runs, sleeps until the next frame has something to do, as a windowless one does.
//
// cog_run reads the gamepads at the start of each frame, windowless or not; cog_test_run starts none, since tests read
// no real gamepad.
//
// cog_test_run opens a windowed test's window before the body and waits, with no time limit, until it can be drawn:
// on Wayland, its first configure acknowledged as it opens; on X11, until the server has mapped it. An offscreen test
// opens no display.

#include "core/core.h"
#include "gfx/gfx.h"
#include "platform/linux/wayland.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#include <stdio.h>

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

// Whether the window opened on Wayland, else on X11: the main thread's.
static bool on_wayland;

// Opens the window on the system cog_choose_window_system picks: NULL, or why it could not.
static const char *open_on_chosen_system(const cog_window_changes *changes) {
    static char why_not[512];
    // X11 is tried wherever Wayland lacks anything, and Wayland chosen again without it where X11 cannot open.
    cog_window_system_facts facts = {.why_no_wayland = cog_wayland_connect(), .may_fall_back_to_x11 = true};
    if (!facts.why_no_wayland) {
        facts.globals = cog_wayland_globals(&facts.global_count);
        facts.libdecor_loads = !cog_libdecor_load();
    }
    cog_window_system_choice choice = cog_choose_window_system(&facts);
    if (!choice.wayland) {
        const char *no_x11 = cog_x11_open_window(changes);
        if (!no_x11) {
            if (!facts.why_no_wayland) cog_wayland_disconnect();
            return nullptr;
        }
        facts.may_fall_back_to_x11 = false;
        choice = cog_choose_window_system(&facts);
        if (!choice.wayland) {
            snprintf(why_not, sizeof why_not, "Wayland: %s; X11: %s", choice.reason, no_x11);
            return why_not;
        }
        core_api->log(COG_LOG_WARN,
                "cog_run: the window is Wayland's anyway, paced by frame callbacks: %s, and X11 cannot be used: %s",
                choice.reason, no_x11);
    }
    on_wayland = true;
    return cog_wayland_open_window(changes);
}

// Opens the window, with gfx's device and surface unless a test put its own surface in place: NULL, or why it could
// not.
static const char *open_window(const cog_window_changes *changes) {
    const char *reason = open_on_chosen_system(changes);
    if (reason) return reason;
    if (cog_hooks.acquire != cog_gfx_acquire_window) return nullptr;
    if (on_wayland)
        cog_gfx_open_window(&(cog_gfx_window){.wayland_display = cog_wayland_connection(),
                                              .wayland_surface = cog_wayland_surface(),
                                              .pixels = reported_pixels});
    else
        cog_gfx_open_window(&(cog_gfx_window){
            .xlib_display = cog_x11_connection(), .xlib_window = cog_x11_window(), .pixels = reported_pixels});
    return nullptr;
}

static void apply_window_changes(const cog_window_changes *changes) {
    if (on_wayland)
        cog_wayland_apply_window_changes(changes);
    else
        cog_x11_apply_window_changes(changes);
}

// Step 1: the gamepads read, the window opened if a setter asked for it, the changes asked applied, and the system's
// events taken.
static void begin_frame(void) {
    cog_linux_gamepads_read(); // nothing unless cog_run started them
    cog_window_begin_frame(open_window, apply_window_changes);
    if (!cog_window_is_open()) return;
    if (on_wayland)
        cog_wayland_read_events();
    else
        cog_x11_read_events();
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
    if (!cog_window_is_open()) return;
    if (on_wayland)
        cog_wayland_close_window_now();
    else
        cog_x11_close_window_now();
}

void cog_run(void) {
    use_window_hooks();
    cog_linux_gamepads_start("/dev/input");
    cog_x11_report_first_display();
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
        cog_window_begin_frame(open_window, apply_window_changes);
        if (!on_wayland) cog_x11_wait_until_mapped();
    }
    int code = cog_test_body(body, payload);
    end_loop();
    return code;
}
