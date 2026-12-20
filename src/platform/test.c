// cog/test.h's steps, shared by every system: the desc checked and its defaults, the steps' clock, cog_test_step,
// the injected input and window events, and the mix rendered with no_audio (api.md, Tests; architecture.md, Testing;
// platform.h). Each system's
// cog_test_run starts its engine between cog_test_begin and cog_test_body.
//
// An injected event is recorded or reported at once, as the system's input and window code do when its event comes,
// a mouse move's delta being the move from the last position, and a gamepad's as a backend tells it, without motors
// and named "": so the next step's update sees it, and an injected resize resizes the surface, or offscreen the target,
// which follow the size reported. Offscreen, the target stands for the window: its size is reported as the window's,
// focused, at scale 1, all of it safe. The app's suspend, resume and low
// memory go to the loop, as each system's own code sends them.
//
// Time in a test is the loop's clock, which reads the frame time times the steps begun, so the updates each step runs
// repeat exactly. With a clock that stands still through a step, the background items of a round all run, whatever
// the budget, so their progress repeats too. core_api->get_time stays the real clock.

#include "audio/audio.h"
#include "platform/platform.h"
#include "cog.h"
#include "core/api.h"

#include <inttypes.h>
#include <math.h>
#include <stdint.h>

constexpr cog_size default_size = {1280, 720};
constexpr double default_frame_time = 1.0 / 60;

// How near a float's frame time must come to 1/n seconds, relative to n, to be taken as exactly that, as 1.0f / 60 is.
constexpr double whole_rate_tolerance = 1e-5;

// All of it is the thread's that cog_test_run was called on.
static struct {
    bool started;  // cog_test_run was called, which runs once per process
    bool may_step; // the body runs, outside a step: a callback stepping is refused
    uint64_t steps;
    double frame_time;
    bool no_audio;
} test;

static double step_clock(void) {
    return (double)test.steps * test.frame_time;
}

// A frame time in seconds, as a double: 1/n exactly for a float rounded from it, so steps never drift from the slots.
static double exact_frame_time(float frame_time) {
    double rate = 1 / (double)frame_time;
    double whole = round(rate);
    return fabs(rate - whole) <= whole * whole_rate_tolerance ? 1 / whole : (double)frame_time;
}

static cog_rect whole(cog_size size) {
    return (cog_rect){0, 0, (float)size.w, (float)size.h};
}

bool cog_test_begin(const cog_test_desc *given, cog_test_fn body, cog_test_desc *desc) {
    static const char call[] = "cog_test_run";
    cog_loop_require(call);
    if (test.started) {
        core_api->fail_at_call(call, "runs once per process");
        return false;
    }
    if (!given) {
        core_api->fail_at_call(call, "desc is NULL");
        return false;
    }
    if (!body) {
        core_api->fail_at_call(call, "body is NULL");
        return false;
    }
    *desc = *given;
    if (!desc->size.w && !desc->size.h) desc->size = default_size;
    if (!cog_loop_gfx()) desc->offscreen = true; // headless: no window, and no target to draw into
    if (!platform_size_ok(call, desc->size)) return false;
    if (!(desc->frame_time >= 0 && isfinite(desc->frame_time))) {
        core_api->fail_at_call(call, "frame_time is %g, not 0 or more", (double)desc->frame_time);
        return false;
    }
    test.started = true;
    test.no_audio = desc->no_audio;
    test.frame_time = desc->frame_time > 0 ? exact_frame_time(desc->frame_time) : default_frame_time;
    cog_hooks.clock = step_clock;
    if (desc->offscreen)
        cog_window_report(
            &(cog_window_state){.size = desc->size, .focused = true, .scale = 1, .safe_area = whole(desc->size)});
    return true;
}

bool cog_test_no_audio(void) {
    return test.no_audio;
}

int cog_test_body(cog_test_fn body, void *payload) {
    test.may_step = true;
    int code = body(payload);
    test.may_step = false;
    return code;
}

// Whether call may run: in cog_test_run's body, outside callbacks and jobs. If not, fails it.
static bool in_body(const char *call) {
    if (test.may_step && core_api->job_get_thread_index() == 0) return true;
    core_api->fail_at_call(call, "valid only in cog_test_run's body, outside callbacks and jobs");
    return false;
}

bool cog_test_step(void) {
    if (!in_body(__func__)) return false;
    test.may_step = false;
    test.steps++;
    bool running = cog_loop_step();
    test.may_step = true;
    return running;
}

// The state reported last, changed by change, reported anew, from the body.
#define INJECT(call, change)                                                                                           \
    do {                                                                                                               \
        if (!in_body(call)) return;                                                                                    \
        cog_window_state state = *cog_window_reported();                                                               \
        change;                                                                                                        \
        cog_window_report(&state);                                                                                     \
    } while (0)

void cog_test_window_resize(cog_size size) {
    if (platform_size_ok(__func__, size)) INJECT(__func__, (state.size = size, state.safe_area = whole(size)));
}

void cog_test_window_focus(bool focused) {
    INJECT(__func__, state.focused = focused);
}

void cog_test_window_minimize(bool minimized) {
    INJECT(__func__, state.minimized = minimized);
}

void cog_test_window_scale(float scale) {
    if (!(scale > 0 && isfinite(scale))) {
        core_api->fail_at_call(__func__, "scale is %g, not more than 0", (double)scale);
        return;
    }
    INJECT(__func__, state.scale = scale);
}

void cog_test_window_safe_area(cog_rect area) {
    INJECT(__func__, state.safe_area = area);
}

void cog_test_window_keyboard_area(cog_rect area) {
    INJECT(__func__, state.keyboard_area = area);
}

void cog_test_window_close(void) {
    if (in_body(__func__)) cog_event_record((cog_event){COG_EVENT_CLOSE});
}

void cog_test_key_down(cog_key key) {
    if (in_body(__func__) && cog_key_ok(__func__, key)) cog_input_key(key, true);
}

void cog_test_key_up(cog_key key) {
    if (in_body(__func__) && cog_key_ok(__func__, key)) cog_input_key(key, false);
}

void cog_test_text(const char *utf8) {
    if (!in_body(__func__)) return;
    if (!utf8) {
        core_api->fail_at_call(__func__, "utf8 is NULL");
        return;
    }
    cog_input_text(utf8);
}

void cog_test_composition(const char *utf8, uint32_t start, uint32_t end) {
    if (!in_body(__func__)) return;
    if (!utf8) {
        core_api->fail_at_call(__func__, "utf8 is NULL");
        return;
    }
    cog_input_composition(utf8, start, end);
}

void cog_test_mouse_move(cog_vec2 position) {
    if (in_body(__func__)) cog_input_mouse_move(position);
}

void cog_test_mouse_button_down(cog_mouse_button button) {
    if (in_body(__func__) && cog_mouse_button_ok(__func__, button)) cog_input_mouse_button(button, true);
}

void cog_test_mouse_button_up(cog_mouse_button button) {
    if (in_body(__func__) && cog_mouse_button_ok(__func__, button)) cog_input_mouse_button(button, false);
}

void cog_test_mouse_wheel(cog_vec2 notches) {
    if (in_body(__func__)) cog_input_mouse_wheel(notches, cog_input_wheel_turned_a_fraction(notches));
}

void cog_test_touch_down(uint64_t id, cog_vec2 position) {
    if (in_body(__func__)) cog_input_touch_down(id, position);
}

void cog_test_touch_move(uint64_t id, cog_vec2 position) {
    if (in_body(__func__)) cog_input_touch_move(id, position);
}

void cog_test_touch_up(uint64_t id) {
    if (in_body(__func__)) cog_input_touch_up(id);
}

// Whether the injection may run: in the body, for a slot in range.
static bool gamepad_slot_ok(const char *call, uint32_t slot) {
    return in_body(call) && cog_gamepad_slot_ok(call, slot);
}

// Fails call unless the backend's call, done, found the slot as it should: false when it had a pad already, to
// connect, or had none.
static void check_slot(const char *call, uint32_t slot, bool done, bool connecting) {
    if (!done) core_api->fail_at_call(call, connecting ? "slot %u has a gamepad already" : "slot %u has no gamepad", slot);
}

void cog_test_gamepad_connect(uint32_t slot) {
    if (gamepad_slot_ok(__func__, slot))
        check_slot(__func__, slot, cog_input_gamepad_connect_slot(slot, "", nullptr, nullptr), true);
}

void cog_test_gamepad_disconnect(uint32_t slot) {
    if (gamepad_slot_ok(__func__, slot)) check_slot(__func__, slot, cog_input_gamepad_disconnect(slot), false);
}

void cog_test_gamepad_button_down(uint32_t slot, cog_gamepad_button button) {
    if (gamepad_slot_ok(__func__, slot) && cog_gamepad_button_ok(__func__, button))
        check_slot(__func__, slot, cog_input_gamepad_button(slot, button, true), false);
}

void cog_test_gamepad_button_up(uint32_t slot, cog_gamepad_button button) {
    if (gamepad_slot_ok(__func__, slot) && cog_gamepad_button_ok(__func__, button))
        check_slot(__func__, slot, cog_input_gamepad_button(slot, button, false), false);
}

void cog_test_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value) {
    if (gamepad_slot_ok(__func__, slot) && cog_gamepad_axis_ok(__func__, axis))
        check_slot(__func__, slot, cog_input_gamepad_axis(slot, axis, value), false);
}

uint32_t cog_test_audio_render(float *samples, uint32_t frames) {
    if (!in_body(__func__)) return 0;
    if (!test.no_audio) {
        core_api->fail_at_call(__func__, "valid only with cog_test_desc's no_audio");
        return 0;
    }
    if (!samples && frames) {
        core_api->fail_at_call(__func__, "samples is NULL with %" PRIu32 " frames", frames);
        return 0;
    }
    return cog_audio_render(samples, frames);
}

void cog_test_app_suspend(void) {
    if (in_body(__func__)) cog_loop_suspend();
}

void cog_test_app_resume(void) {
    if (in_body(__func__)) cog_loop_resume();
}

void cog_test_app_low_memory(void) {
    if (in_body(__func__)) cog_loop_low_memory();
}
