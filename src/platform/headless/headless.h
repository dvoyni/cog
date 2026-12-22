// Headless platform's private header: its virtual window, its run and test_run, and the device calls that reach
// nothing, over builtin platform's base (architecture.md, Headless platform; ../builtin/base/base.h).

#ifndef COG_PLATFORM_HEADLESS_H
#define COG_PLATFORM_HEADLESS_H

#include "platform/builtin/base/base.h"

// ---- The virtual window (window.c)

// Step 1 of a frame, the main thread's: makes the window once a setter asked for it, applies the changes asked since,
// and reports the display and the cursor's lock. As it makes the window, unless a test put its own frames in place, it
// has the frames render into the registered gfx's offscreen target at the window's size, and gfx make it.
void cog_platform_headless_begin_frame(void);

// ---- cog_run's frames, on the main thread (run.c)

// Starts the loop with the clock at 0, which only frames move, and the first frame due at once. cog_hooks.begin_frame
// is the caller's to fill.
void cog_platform_headless_start_run(void);

// Drops the lag past the most allowed from the schedule in wall time, and gives how long until the next frame falls due
// by it, in seconds, 0 or less once it has: called before each frame.
double cog_platform_headless_schedule_next_frame(void);

// Runs a frame and its one update, waited for, then moves the clock and the schedule by the update's step. False once
// the game has quit.
bool cog_platform_headless_run_frame(void);

// ---- Closing from outside, native alone

// From any thread, and from a signal's handler: asks the next frame to close as a window's close button does
// (native/run.c).
void cog_platform_headless_ask_to_close(void);

// Has the system's asks to end the process close the game instead, and gives them back what they did before: SIGINT and
// SIGTERM on Linux and macOS (posix/signals.c), the console's Ctrl+C, Ctrl+Break, close and shutdown on Windows
// (windows/console.c), and nothing on Android and iOS, whose system ends apps its own way.
void cog_platform_headless_start_hearing_close(void);
void cog_platform_headless_stop_hearing_close(void);

// ---- The apis' own (each named for its field)

// native/run.c's, and the web's web/run.c's.
void cog_platform_headless_run(void);
int cog_platform_headless_test_run(const cog_test_desc *given, cog_test_fn body, void *payload);

// device.c's: the arguments are checked as builtin checks them, and nothing is done.
void cog_platform_headless_open_url(const char *url, uint32_t flags);
void cog_platform_headless_set_keep_awake(bool awake);
void cog_platform_headless_vibrate(float strength, float seconds);

#endif // COG_PLATFORM_HEADLESS_H
