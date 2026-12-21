// cog/test.h: drives the engine one frame at a time, in place of cog_run's loop. Transcribed from docs/api.md, Tests;
// a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TEST_H
#define COG_PUBLIC_TEST_H

#include "plugins/core.h"
#include "math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_test_desc {
    cog_size size;        // the window's size, or the offscreen target's; {0, 0} = 1280×720
    bool     offscreen;   // no window and no system UI: render draws into a texture of `size`
    bool     no_audio;    // no audio device: the test pulls the mix with audio_api->test_render
    float    frame_time;  // seconds each step advances time by; 0 = 1/60
} cog_test_desc;

typedef int (*cog_test_fn)(void *payload);   // the test's body; returns the program's exit code

// Called once, from main(), in place of cog_run. Calls the registered platform's test_run, which starts the engine and
// calls body, where a loop of platform_api->test_step steps it; without core or platform registered, ends the process
// saying why. Windowed, the window is shown before body runs: on a locked screen or a sleeping display, it waits for
// them. Returns body's result; on iOS, where UIKit never gives control back, exits the process with it.
COG_API int  cog_test_run(const cog_test_desc *desc, cog_test_fn body, void *payload);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TEST_H
