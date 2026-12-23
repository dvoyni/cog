// cog_test_run's steps, shared by every system: the desc checked and its defaults, the steps' clock, platform_api's
// test_step, the injected input and window events, the device loss asked of gfx, and the check of the body that
// audio's test_render makes (api.md, platform, Tests; architecture.md, Testing; base.h). Each system's
// cog_test_run starts its engine between cog_test_begin and cog_test_body.
//
// An injected event is recorded or reported at once, as the system's input and window code do when its event comes,
// a mouse move's delta being the move from the last position, and a gamepad's as a backend tells it, without motors
// and named "": so the next step's update sees it, and an injected resize resizes the surface, or offscreen the target,
// which follow the size reported. Offscreen, the target stands for the window: its size is reported as the window's,
// focused, at scale 1, all of it safe. The app's suspend, resume and low
// memory go to the loop, as each system's own code sends them. Input is injected under cog_run too, on the main thread,
// as an agent plays; the rest from cog_test_run's body alone.
//
// Time in a test is the loop's clock, which reads the frame time times the steps begun, so the updates each step runs
// repeat exactly. Background work is the main thread's, workers or not, one round a step, and with a clock that stands
// still through a step, the items of a round all run, whatever the budget above 0, so a load takes the same steps every
// run. Errors' repeats are counted by the same clock. core_api->get_time stays the real clock.

#include "platform/builtin/base/base.h"
#include "core/builtin/core.h"
#include "cog.h"
#include "core/api.h"

#include <math.h>
#include <stdint.h>

constexpr cog_size default_size = {1280, 720};
constexpr double default_frame_time = 1.0 / 60;

// How near a float's frame time must come to 1/n seconds, relative to n, to be taken as exactly that, as 1.0f / 60 is.
constexpr double whole_rate_tolerance = 1e-5;

// All of it is the thread's that cog_test_run was called on.
static struct {
    bool started;  // cog_test_run was called, which runs once per process
    bool running;  // between cog_test_begin and cog_test_end
    bool may_step; // the body runs, outside a step: a callback stepping is refused
    uint64_t steps; // atomic, as any thread that fails reads the clock
    double frame_time;
    bool no_audio;
} test;

static double step_clock(void) {
    return (double)__atomic_load_n(&test.steps, __ATOMIC_RELAXED) * test.frame_time;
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
    if (!cog_loop_gfx_get()) desc->offscreen = true; // headless: no window, and no target to draw into
    if (!platform_size_ok(call, desc->size)) return false;
    if (!(desc->frame_time >= 0 && isfinite(desc->frame_time))) {
        core_api->fail_at_call(call, "frame_time is %g, not 0 or more", (double)desc->frame_time);
        return false;
    }
    test.started = test.running = true;
    test.no_audio = desc->no_audio;
    test.frame_time = desc->frame_time > 0 ? exact_frame_time(desc->frame_time) : default_frame_time;
    cog_hooks.clock = step_clock;
    cog_job_keep_background_on_main(true);
    cog_count_errors_by(step_clock);
    if (desc->offscreen)
        cog_window_report(
            &(cog_window_state){.size = desc->size, .focused = true, .scale = 1, .safe_area = whole(desc->size)});
    return true;
}

void cog_test_end(void) {
    if (!test.running) return;
    test.running = false;
    cog_job_keep_background_on_main(false);
    cog_count_errors_by(nullptr);
}

bool platform_is_test_without_audio(void) {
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

bool platform_test_body_ok(const char *call) {
    return in_body(call);
}

bool platform_test_step(void) {
    if (!in_body("platform_api->test_step")) return false;
    test.may_step = false;
    __atomic_fetch_add(&test.steps, 1, __ATOMIC_RELAXED);
    bool running = cog_loop_step();
    test.may_step = true;
    return running;
}

// Asks the registry's gfx for a loss, from any thread, under cog_run too; nothing without gfx, which has no device.
void platform_test_lose_device(void) {
    const cog_gfx_api *gfx = cog_loop_gfx_get();
    if (gfx) gfx->lose_device();
}

// The state reported last, changed by change, reported anew, from the body.
#define INJECT(call, change)                                                                                           \
    do {                                                                                                               \
        if (!in_body(call)) return;                                                                                    \
        cog_window_state state = *cog_window_reported();                                                               \
        change;                                                                                                        \
        cog_window_report(&state);                                                                                     \
    } while (0)

void platform_test_window_resize(cog_size size) {
    static const char call[] = "platform_api->test_window_resize";
    if (platform_size_ok(call, size)) INJECT(call, (state.size = size, state.safe_area = whole(size)));
}

void platform_test_window_focus(bool focused) {
    INJECT("platform_api->test_window_focus", state.focused = focused);
}

void platform_test_window_minimize(bool minimized) {
    INJECT("platform_api->test_window_minimize", state.minimized = minimized);
}

void platform_test_window_scale(float scale) {
    static const char call[] = "platform_api->test_window_scale";
    if (!(scale > 0 && isfinite(scale))) {
        core_api->fail_at_call(call, "scale is %g, not more than 0", (double)scale);
        return;
    }
    INJECT(call, state.scale = scale);
}

void platform_test_window_safe_area(cog_rect area) {
    INJECT("platform_api->test_window_safe_area", state.safe_area = area);
}

void platform_test_window_keyboard_area(cog_rect area) {
    INJECT("platform_api->test_window_keyboard_area", state.keyboard_area = area);
}

void platform_test_window_close(void) {
    if (in_body("platform_api->test_window_close")) cog_event_record((cog_event){COG_EVENT_CLOSE});
}

// Whether call may inject input: on the main thread while the loop runs, cog_run's or cog_test_run's, outside an
// update. If not, fails it.
static bool is_input_allowed(const char *call) {
    if (cog_loop_is_ready_for_input()) return true;
    core_api->fail_at_call(call, "valid only on the main thread while the loop runs, outside an update");
    return false;
}

void platform_test_key_down(cog_key key) {
    static const char call[] = "platform_api->test_key_down";
    if (is_input_allowed(call) && cog_key_ok(call, key)) cog_input_key(key, true);
}

void platform_test_key_up(cog_key key) {
    static const char call[] = "platform_api->test_key_up";
    if (is_input_allowed(call) && cog_key_ok(call, key)) cog_input_key(key, false);
}

void platform_test_text(const char *utf8) {
    static const char call[] = "platform_api->test_text";
    if (!is_input_allowed(call)) return;
    if (!utf8) {
        core_api->fail_at_call(call, "utf8 is NULL");
        return;
    }
    cog_input_text(utf8);
}

void platform_test_composition(const char *utf8, uint32_t start, uint32_t end) {
    static const char call[] = "platform_api->test_composition";
    if (!is_input_allowed(call)) return;
    if (!utf8) {
        core_api->fail_at_call(call, "utf8 is NULL");
        return;
    }
    cog_input_composition(utf8, start, end);
}

void platform_test_mouse_move(cog_vec2 position) {
    if (is_input_allowed("platform_api->test_mouse_move")) cog_input_mouse_move(position);
}

void platform_test_mouse_button_down(cog_mouse_button button) {
    static const char call[] = "platform_api->test_mouse_button_down";
    if (is_input_allowed(call) && cog_mouse_button_ok(call, button)) cog_input_mouse_button(button, true);
}

void platform_test_mouse_button_up(cog_mouse_button button) {
    static const char call[] = "platform_api->test_mouse_button_up";
    if (is_input_allowed(call) && cog_mouse_button_ok(call, button)) cog_input_mouse_button(button, false);
}

void platform_test_mouse_wheel(cog_vec2 notches) {
    if (is_input_allowed("platform_api->test_mouse_wheel"))
        cog_input_mouse_wheel(notches, cog_input_wheel_turned_a_fraction(notches));
}

void platform_test_touch_down(uint64_t id, cog_vec2 position) {
    if (is_input_allowed("platform_api->test_touch_down")) cog_input_touch_down(id, position);
}

void platform_test_touch_move(uint64_t id, cog_vec2 position) {
    if (is_input_allowed("platform_api->test_touch_move")) cog_input_touch_move(id, position);
}

void platform_test_touch_up(uint64_t id) {
    if (is_input_allowed("platform_api->test_touch_up")) cog_input_touch_up(id);
}

static bool is_gamepad_family_valid(const char *call, cog_gamepad_family family) {
    if ((unsigned)family < COG_GAMEPAD_FAMILY_COUNT) return true;
    core_api->fail_at_call(call, "family %d is not a cog_gamepad_family", (int)family);
    return false;
}

// Whether call may inject into slot's pad, itself injected. A real one is its backend's alone, which would not know it
// gone or its state changed. If not, fails call.
static bool is_gamepad_injection_allowed(const char *call, uint32_t slot) {
    if (!is_input_allowed(call) || !cog_gamepad_slot_ok(call, slot)) return false;
    if (cog_input_is_gamepad_injected(slot)) return true;
    core_api->fail_at_call(call, "slot %u has no injected gamepad", slot);
    return false;
}

void platform_test_gamepad_connect(uint32_t slot, cog_gamepad_family family) {
    static const char call[] = "platform_api->test_gamepad_connect";
    if (!is_input_allowed(call) || !cog_gamepad_slot_ok(call, slot) || !is_gamepad_family_valid(call, family)) return;
    if (!cog_input_gamepad_inject(slot, family)) core_api->fail_at_call(call, "slot %u has a gamepad already", slot);
}

uint32_t platform_test_gamepad_connect_free_slot(cog_gamepad_family family) {
    static const char call[] = "platform_api->test_gamepad_connect_free_slot";
    if (!is_input_allowed(call) || !is_gamepad_family_valid(call, family)) return COG_GAMEPAD_COUNT;
    uint32_t slot = 0;
    while (slot < COG_GAMEPAD_COUNT && !cog_input_gamepad_inject(slot, family)) slot++;
    return slot;
}

void platform_test_gamepad_disconnect(uint32_t slot) {
    static const char call[] = "platform_api->test_gamepad_disconnect";
    if (is_gamepad_injection_allowed(call, slot)) cog_input_gamepad_disconnect(slot);
}

void platform_test_gamepad_button_down(uint32_t slot, cog_gamepad_button button) {
    static const char call[] = "platform_api->test_gamepad_button_down";
    if (is_gamepad_injection_allowed(call, slot) && cog_gamepad_button_ok(call, button))
        cog_input_gamepad_button(slot, button, true);
}

void platform_test_gamepad_button_up(uint32_t slot, cog_gamepad_button button) {
    static const char call[] = "platform_api->test_gamepad_button_up";
    if (is_gamepad_injection_allowed(call, slot) && cog_gamepad_button_ok(call, button))
        cog_input_gamepad_button(slot, button, false);
}

void platform_test_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value) {
    static const char call[] = "platform_api->test_gamepad_axis";
    if (is_gamepad_injection_allowed(call, slot) && cog_gamepad_axis_ok(call, axis))
        cog_input_gamepad_axis(slot, axis, value);
}

void platform_test_app_suspend(void) {
    if (in_body("platform_api->test_app_suspend")) cog_loop_suspend();
}

void platform_test_app_resume(void) {
    if (in_body("platform_api->test_app_resume")) cog_loop_resume();
}

void platform_test_app_low_memory(void) {
    if (in_body("platform_api->test_app_low_memory")) cog_loop_low_memory();
}
