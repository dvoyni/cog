// cog/test.h: drives the engine one frame at a time, in place of cog_run's loop. Transcribed from docs/api.md, Tests;
// a change here changes api.md in the same commit.

#ifndef COG_PUBLIC_TEST_H
#define COG_PUBLIC_TEST_H

#include "core.h"
#include "math.h"
#include "platform.h"
#include "ecs.h"
#include "ui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_test_desc {
    cog_size size;        // the window's size, or the offscreen target's; {0, 0} = 1280×720
    bool     offscreen;   // no window and no system UI: render draws into a texture of `size`
    bool     no_audio;    // no audio device: the test pulls the mix with cog_test_audio_render
    float    frame_time;  // seconds each step advances time by; 0 = 1/60
} cog_test_desc;

typedef int (*cog_test_fn)(void *payload);   // the test's body; returns the program's exit code

// Called once, from main(), in place of cog_run. Starts the engine and calls body where a loop of steps can run.
// Windowed, the window is shown before body runs: on a locked screen or a sleeping display, it waits for them.
// Returns body's result; on iOS, where UIKit never gives control back, exits the process with it.
COG_API int  cog_test_run(const cog_test_desc *desc, cog_test_fn body, void *payload);

// One display frame: the injected events, every update due (waited for), background jobs within the budget, render
// and present, which draws what the updates left. Time advances by frame_time, and the updates due are those whose
// slots fall within it. false once the engine has quit; the step whose update quit renders nothing.
COG_API bool cog_test_step(void);

COG_API COG_THREADSAFE void cog_test_lose_device(void);   // the device is lost at the next step, or the next frame under cog_run, as a real loss

// Injected events: queued as if the system sent them; the next step's update sees them. No real gamepad is read.
COG_API void cog_test_key_down(cog_key key);                        // of a key already down: the system's repeat
COG_API void cog_test_key_up(cog_key key);
COG_API void cog_test_text(const char *utf8);                       // typed text, as an IME commits it
COG_API void cog_test_composition(const char *utf8, uint32_t start, uint32_t end);   // the IME's composition, whole, its caret or range in bytes; "" ends it
COG_API void cog_test_mouse_move(cog_vec2 position);                // window pixels; the delta is the move from the last
COG_API void cog_test_mouse_button_down(cog_mouse_button button);
COG_API void cog_test_mouse_button_up(cog_mouse_button button);
// A wheel's turn of a fraction of a notch on either axis is listed precise, as on a system that does not tell.
COG_API void cog_test_mouse_wheel(cog_vec2 notches);                // +Y = away from the user, +X = right
COG_API void cog_test_touch_down(uint64_t id, cog_vec2 position);
COG_API void cog_test_touch_move(uint64_t id, cog_vec2 position);
COG_API void cog_test_touch_up(uint64_t id);
COG_API void cog_test_gamepad_connect(uint32_t slot);               // into a slot without a pad: named "", without motors
COG_API void cog_test_gamepad_disconnect(uint32_t slot);            // this and the three below: of a slot with a pad
COG_API void cog_test_gamepad_button_down(uint32_t slot, cog_gamepad_button button);
COG_API void cog_test_gamepad_button_up(uint32_t slot, cog_gamepad_button button);
COG_API void cog_test_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value);
COG_API void cog_test_window_resize(cog_size size);
COG_API void cog_test_window_focus(bool focused);
COG_API void cog_test_window_close(void);                           // the user asked to close it
COG_API void cog_test_window_minimize(bool minimized);
COG_API void cog_test_window_scale(float scale);
COG_API void cog_test_window_safe_area(cog_rect area);
COG_API void cog_test_window_keyboard_area(cog_rect area);
COG_API void cog_test_app_suspend(void);
COG_API void cog_test_app_resume(void);
COG_API void cog_test_app_low_memory(void);

// Clicks entity's centre with the left button, as ui_api->get_window_rect gives it from the last layout: injects a
// mouse move there, a press and a release, which the next step's ui_api->input takes as a click in one update. False,
// failing, injecting nothing, where entity is out of sight, or the pointer would hit another target or none there.
COG_API bool cog_test_ui_click(cog_ui ui, cog_entity entity);

// With no_audio: renders the next frames of the mix into samples, interleaved stereo at 48 kHz.
// Silence while the app is suspended, its voices holding their places. Returns the frames written.
COG_API uint32_t cog_test_audio_render(float *samples, uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_TEST_H
