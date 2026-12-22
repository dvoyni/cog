// Headless platform's private header: its virtual window, its test_run and the device calls that reach nothing, over
// builtin platform's base (architecture.md, Headless platform; ../builtin/base/base.h).

#ifndef COG_PLATFORM_HEADLESS_H
#define COG_PLATFORM_HEADLESS_H

#include "platform/builtin/base/base.h"

// ---- The virtual window (window.c)

// Step 1 of a frame, the main thread's: makes the window once a setter asked for it, applies the changes asked since,
// and reports the display and the cursor's lock. As it makes the window, unless a test put its own frames in place, it
// has the frames render into the registered gfx's offscreen target at the window's size, and gfx make it.
void cog_platform_headless_begin_frame(void);

// ---- The api's own (each named for its field)

// native/run.c's, and the web's web/run.c's.
int cog_platform_headless_test_run(const cog_test_desc *given, cog_test_fn body, void *payload);

// device.c's: the arguments are checked as builtin checks them, and nothing is done.
void cog_platform_headless_open_url(const char *url);
void cog_platform_headless_set_keep_awake(bool awake);
void cog_platform_headless_vibrate(float strength, float seconds);

// Not implemented yet (stubs.c).
void cog_platform_headless_run(void);

#endif // COG_PLATFORM_HEADLESS_H
