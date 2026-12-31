// platform's base header: builtin platform's code that reaches no device, which another implementation of platform may
// build on (architecture.md, Headless and Repository): the main loop, the tests' steps, the events, the input, the
// window's records, the file space with its packs and disks, and the reading of the machine's info. Base calls no
// implementation by name: one drives its loop, fills its hooks and tells it what happens.

#ifndef COG_PLATFORM_BASE_H
#define COG_PLATFORM_BASE_H

#include "cog.h"
#include "platform/builtin/base/pack_format.h"

#include <stddef.h>
#include <stdint.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__wasm__)
// Declares a function cog.js gives game.wasm, as the "cog" module's import of name.
#define COG_JS(name) [[clang::import_module("cog"), clang::import_name(name)]]
#endif

// ---- The main loop (architecture.md, Main loop and Threading). Each system's driver runs cog_loop_frame on the main
// thread, once per display frame: cog_run's own loop while windowless, the display link, requestAnimationFrame. A
// frame runs the four steps:
//
// 1. Unless an update is running or the window is minimised: cog_hooks.wait_for_surface, the wait for the display. Then
//    cog_hooks.begin_frame: pending window changes, the window made if needed, events processed and input recorded.
// 2. The background budget's renewal; the work queued with platform_loop_queue, in order; the plugins' frame; then,
//    where the main thread runs background work (cog_job_is_background_on_main), its items within what the queued work
//    left of the budget, by cog_hooks.clock.
// 3. Unless an update is running: the updates due by cog_hooks.clock, in one job on a worker, or inline where there
//    are no workers, the events recorded before it delivered at its start, each update given the input snapshot, the
//    debug shapes' clear and the resource progress event first and followed by the high-priority items it left. With
//    no update callback, a job runs only to deliver events. While paused, one update of a step's, if any is left, and
//    else, at the updates' rate, a job only to deliver events. The frame waits for the job, 0.1 s at most, applying the
//    work queued meanwhile, then applies what is left of it.
// 4. Once no update is running: the target from cog_hooks.acquire, or, while the window is minimised, from gfx's
//    acquire_unseen, which gives one only for a frame gfx_api->read_frame asked for; the render callback given it, then
//    cog_hooks.present. With no target, as when windowless, nothing renders. Then the plugins' between_updates, given
//    how many updates have run. A job that outlasts its frame's wait leaves this step to the first frame that finds it
//    ended, which starts no other before it.
//
// A frame asked to suspend runs the last update in place of steps 3 and 4, and from then on frames run neither until
// the resume, nor the plugins' frame and between_updates (see cog_loop_suspend).
//
// Update k falls due at k steps of 1/rate seconds after the loop started, counted from there rather than from summed
// sleeps, so late frames and slow updates are caught up; beyond max_lag's worth of updates, those owed are dropped.

// The hooks a frame calls. The system's window, events, input and surface code fills them before the loop starts, those
// of its frames by cog_loop_use_window_frames or the offscreen target's below, and tests put a fake clock and surface
// in their place: with a fake acquire, the window opens without gfx's device and surface; headless platform's run has a
// clock of its own. NULL does nothing, and acquire's NULL renders nothing.
typedef struct cog_loop_hooks {
    double (*clock)(void);              // the loop's time, in seconds: core_api->get_time unless replaced
    void (*begin_frame)(void);          // step 1
    void (*wait_for_surface)(void);     // step 1, before begin_frame: until the window's surface can take a frame
    cog_gfx_texture (*acquire)(void);   // step 4, not minimised: this frame's target, or 0 to render nothing this frame
    void (*present)(void);              // step 4, after the render callback: submits and presents
    void (*hide_window)(void);          // cog_loop_stop's, once the last update has ended: a desktop's window, if open
} cog_loop_hooks;

extern cog_loop_hooks cog_hooks;

// The modules cog_run and cog_test_run reach, through the registry alone (architecture.md, Plugins). Core and platform
// are registered, since src/platform/run.c checked them before it called platform_run or platform_test_run.
//
// The registered gfx, got from the registry and kept once found, from any thread: NULL where the game composed none,
// when nothing renders and no window of the system's opens (cog_window_begin_frame). scene is the loop's own: without
// it, the default render draws nothing and there are no debug shapes.
const cog_gfx_api *cog_loop_gfx_get(void);

// Puts the window's frames in cog_hooks, through cog_loop_gfx_get's, its present keeping what gfx's returned for
// cog_loop_has_presented: its acquire with its wait, and its present, each where no test put its own in place. Without
// gfx, nothing is waited for, acquiring gives 0 and presenting does nothing.
void cog_loop_use_window_frames(void);

// cog_hooks' acquire and present of the offscreen target's frames, the same.
cog_gfx_texture cog_loop_acquire_offscreen(void);
void cog_loop_present_offscreen(void);

// For the system's window code once its window has opened: gfx's device and surface on window, unless a test put its
// own acquire in place or there is no gfx; and its surface let go, keeping the device, where there is one.
void cog_loop_open_window(const cog_gfx_window *window);
void cog_loop_drop_surface(void);

// For an offscreen cog_test_run: gfx's device and the target of pixels' size, unless a test put its own acquire in
// place or there is no gfx. On the web, where the device comes later, cog_web_wait_for_offscreen_device waits for it.
void cog_loop_open_offscreen(cog_size (*pixels)(void));

// Starts the loop: logs cog's version, counts updates from cog_hooks.clock's time, and runs the plugins' init. Called
// once, by cog_run and cog_test_run, before the first window and frame.
void cog_loop_start(void);

// Runs one frame on the main thread. False once the engine has quit, when it runs nothing.
bool cog_loop_frame(void);

// Whether the frame or step last begun presented the window through gfx, for a driver that sleeps after one that did
// not. False for a present a test put in cog_hooks.
bool cog_loop_has_presented(void);

// Waits for the running update job, if any, to finish: for tests' steps, for cog_run as it ends, and for a driver whose
// frames each wait for their update.
void cog_loop_wait_for_update(void);

// From any thread: whether input may be injected here: on the main thread while the loop runs, and in no update, which
// may run there too, as it does where there are no workers.
bool cog_loop_is_ready_for_input(void);

// platform_api->test_step's frame, its steps in the order a test reads them: step 1, the queued work and the plugins'
// frame; the updates due before cog_hooks.clock's time, not one falling at it, started and waited for, so a step
// advancing over n slots runs n; the work they queued; the background items within the budget; then, unless the engine
// has quit, render and present, drawing what the updates left, and the plugins' between_updates. False once the engine
// has quit, returned once the writes in flight have completed; it then runs nothing else.
bool cog_loop_step(void);

// For a driver without a display to pace it: when the next frame has something to do, by cog_hooks.clock, and the
// word that moves when that changes sooner, as when an update ends or the game quits. A driver reads the word, then
// the time, and sleeps until either changes, as cog_loop_sleep does.
double cog_loop_next_frame_time(void);
extern volatile uint32_t cog_loop_signal;

// The most lag caught up, in seconds, as platform_api->set_update_rate set it or the default: for a driver that keeps a
// schedule of its own.
double cog_loop_max_lag_get(void);

// Sleeps until the next frame has something to do, or the signal moves. Native only: nothing sleeps on the web.
void cog_loop_sleep(void);

// Queues fn to run on the main thread, after the work queued before it, at step 2 of the next frame, or at this frame's
// step 3, while its updates run or once they have ended, so what an update queues is applied before the render that
// draws it, and may be beside the rest of that update. Once fn queues itself again, what is queued waits for the
// updates' end. fn is given a copy of size bytes from data, aligned for any C type, which lives until fn returns. From
// any thread: resource uploads and their updates, and whatever else belongs on the main thread. Work queued before
// cog_run is applied in its first frame, before the first update and render.
void platform_loop_queue(void (*fn)(void *data), const void *data, size_t size);

// Ends the loop as cog_run and cog_test_run end, on the main thread: waits for the running update, hides the window
// through cog_hooks.hide_window, so that the player waits for nothing after it, waits for the writes in flight, then
// runs the plugins' shutdown, builtin gfx's waiting for the GPU's submitted work, and calls cog_test_end.
void cog_loop_stop(void);

// The app's lifecycle (architecture.md, Window events and lifecycle), as each system reports it.
//
// cog_loop_suspend, the main thread's, asks the next frame or step to suspend, unless suspended or asked already. That
// frame waits for a running update, then runs one last update in place of those due, or none while paused, the events
// recorded delivered at its start with suspend last, waits for it and for the writes in flight, as
// cog_file_wait_for_writes does, and runs the plugins' suspend. From then on frames run no update and no render, and
// the events recorded wait for the resume. A system whose app stops once its callback returns runs that frame from the
// callback.
void cog_loop_suspend(void);

// The main thread's: once suspended, runs the plugins' resume, records resume ahead of the events waiting, and counts
// the updates due from now on, so the time suspended is neither caught up nor counted in platform_loop_time. Otherwise,
// it does nothing.
void cog_loop_resume(void);

// From any thread, as the system warns that memory is low: the next frame records the low-memory event, as queued work.
void cog_loop_low_memory(void);

// The main thread's, or an update's: cog_hooks.clock's time less the time spent suspended or paused, each update of a
// step moving it by its length. The scene clocks advance by it from update to update, and ui goes by it.
double platform_loop_time(void);

// The main thread's: the frames and steps begun so far, each counted as it begins.
uint64_t platform_loop_frames(void);

// The loop paused, stepped and resumed, from any thread (architecture.md, Main loop, Pausing and stepping). It is the
// updates' pause alone, which a suspend neither makes nor ends.
void platform_loop_pause(void);
void platform_loop_step(uint32_t updates);
void platform_loop_resume(void);
bool platform_is_loop_paused(void);
uint32_t platform_loop_get_steps_left(void);

// From any thread: whether platform_api->on_update gave the loop a callback, without which no update runs.
bool platform_has_update_callback(void);

// ---- The machine's info (architecture.md, Platform info and device): base/info.c's, over each system's info file

// What a system tells of itself, read once. What it does not tell stays "" or 0.
typedef struct cog_system_info {
    char os_name[32];
    char os_version[65]; // as long as Linux's uname release
    char device_vendor[64];
    char device_name[64];
    char cpu_name[128];
    char locale[36]; // the user's first preferred language, in the system's form: "en-US", "en_US.UTF-8"
    uint32_t cpu_cores;
    uint64_t ram_total;
} cog_system_info;

// Each system's, from any thread: fills *info, all zero when given, as the first platform_api->get_platform_info or
// locale_api->get_language asks.
void cog_system_read_info(cog_system_info *info);

// The locale tag's form, every system's, made in place: the system's name up to any encoding or modifier, "_" made
// "-", so "en_US.UTF-8" and "en-US" both give "en-US"; "C" and "POSIX", which name no language, give "".
void cog_locale_make_tag(char *locale);

// Registers the language's api, which builtin's and headless's register functions both do.
void cog_platform_register_locale(void);

// Each system's, from any thread: the RAM available now, in bytes; 0 when it cannot tell.
uint64_t cog_system_ram_available(void);

// Each system's, from any thread: the memory the whole process holds now, in bytes, as architecture.md's Memory table
// says for each; 0 when it cannot tell.
uint64_t cog_system_read_process_bytes(void);

#if defined(__APPLE__)
// Platform info on macOS and iOS, base/apple/info.c's, from any thread: a sysctl's string into to, "" where it
// cannot be read or does not fit; and what both systems read alike into *info: the vendor, the CPU's name, the logical
// cores, the total RAM and the language.
void cog_apple_read_sysctl(const char *name, char *to, size_t size);
void cog_apple_read_info(cog_system_info *info);
#endif

// ---- The device calls' arguments (architecture.md, Platform info and device): base/device.c's, from any thread

// Whether browser_api->open_url may be given url and flags: url not NULL, not empty, and with a scheme, and flags of
// COG_BROWSER_*'s alone. If not, fails call.
bool cog_check_url(const char *call, const char *url, uint32_t flags);

// Whether platform_api->vibrate may be given strength and seconds: from 0 to 1, and 0 or more. If not, fails call.
bool cog_check_vibration(const char *call, float strength, float seconds);

// ---- Tests (architecture.md, Testing). The thread's that cog_test_run was called on.

// Each system's platform_test_run, given its arguments, first calls this: false, failing cog_test_run with why, when it
// has run before or its arguments are wrong. Otherwise fills *desc from given, with the default size for {0, 0} and
// offscreen where there is no gfx, so a test without gfx runs headless, and puts the steps' clock in cog_hooks, which
// reads the frame time times the steps begun, background work on the main thread, workers or not, and errors' repeats
// on the steps' clock, those before forgotten. The system then starts its engine as desc says, with cog_loop_start, and
// calls the body through cog_test_body.
bool cog_test_begin(const cog_test_desc *given, cog_test_fn body, cog_test_desc *desc);

// Undoes the last two as the test ends: from cog_loop_stop, or a platform_test_run that gives up after cog_test_begin.
// Does nothing under cog_run.
void cog_test_end(void);

// Calls body with payload, letting it step; its exit code.
int cog_test_body(cog_test_fn body, void *payload);

// platform_api's test calls: the step, the device loss asked of the registry's gfx, from any thread and under cog_run
// too, injected input, on the main thread under cog_run too (see cog_loop_is_ready_for_input), the other injected
// events, and the check of the body, each failing its field's call, as platform_api->test_step, where it may not run;
// and whether the desc asked for no_audio, false under cog_run.
bool platform_test_body_ok(const char *call);
bool platform_is_test_without_audio(void);
bool platform_test_step(void);
void platform_test_lose_device(void);
void platform_test_window_resize(cog_size size);
void platform_test_window_focus(bool focused);
void platform_test_window_minimize(bool minimized);
void platform_test_window_scale(float scale);
void platform_test_window_safe_area(cog_rect area);
void platform_test_window_keyboard_area(cog_rect area);
void platform_test_window_close(void);
void platform_test_key_down(cog_key key);
void platform_test_key_up(cog_key key);
void platform_test_text(const char *utf8);
void platform_test_composition(const char *utf8, uint32_t start, uint32_t end);
void platform_test_mouse_move(cog_vec2 position);
void platform_test_mouse_button_down(cog_mouse_button button);
void platform_test_mouse_button_up(cog_mouse_button button);
void platform_test_mouse_wheel(cog_vec2 notches);
void platform_test_touch_down(uint64_t id, cog_vec2 position);
void platform_test_touch_move(uint64_t id, cog_vec2 position);
void platform_test_touch_up(uint64_t id);
void platform_test_gamepad_connect(uint32_t slot, cog_gamepad_family family);
uint32_t platform_test_gamepad_connect_free_slot(cog_gamepad_family family);
void platform_test_gamepad_disconnect(uint32_t slot);
void platform_test_gamepad_button_down(uint32_t slot, cog_gamepad_button button);
void platform_test_gamepad_button_up(uint32_t slot, cog_gamepad_button button);
void platform_test_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value);
void platform_test_app_suspend(void);
void platform_test_app_resume(void);
void platform_test_app_low_memory(void);

// ---- Events (architecture.md, Window events and lifecycle)

// The main thread records events as they happen. As the update job starts, the main thread takes those recorded so
// far, and the job delivers them at its start, before the update callback, in order, each to the callback set as it is
// delivered: an event with no callback is dropped, but a close with none quits.

typedef enum cog_event_kind {
    COG_EVENT_CLOSE,
    COG_EVENT_RESIZE,
    COG_EVENT_FOCUS,
    COG_EVENT_GAMEPAD,
    COG_EVENT_SUSPEND,
    COG_EVENT_RESUME,
    COG_EVENT_LOW_MEMORY,
    COG_EVENT_CALL, // another plugin's, recorded with platform_api->event_record: its fn called with its payload
} cog_event_kind;

typedef struct cog_event {
    cog_event_kind kind;
    union {
        cog_size size; // resize's, in pixels
        bool focused;  // focus's
        struct {
            uint32_t slot;
            bool connected;
        } gamepad; // a gamepad's connection or disconnection
        struct {
            cog_event_fn fn;
            void *payload;
        } call; // a call's
    };
} cog_event;

void cog_event_record(cog_event event);       // the main thread's
void cog_event_record_first(cog_event event); // the main thread's: ahead of those recorded and not yet taken
bool cog_events_recorded(void);         // the main thread's: whether any is recorded and not yet taken
void cog_events_take(void);             // the main thread's, while no update runs
void cog_events_deliver(void);          // the update job's, at its start

// ---- Input (architecture.md, Input)

// The main thread records input as each system's translation sees it, and the update's thread takes the snapshot the
// getters read as each update starts, before the update callback, with the ordered events recorded since the last: the
// pointer's, the keys', typed text and the composition. A focus loss releases everything still down, gamepads' buttons
// included, and lifts every finger.

// A down while the key is down is the system's repeat; COG_KEY_UNKNOWN records nothing.
void cog_input_key(cog_key key, bool down);
void cog_input_key_repeat(cog_key key); // the system marked a down as its repeat: repeated, never pressed or down
void cog_input_mouse_button(cog_mouse_button button, bool down);
void cog_input_mouse_move(cog_vec2 position); // window pixels; the delta is the move from the last position
// A move the system measured itself, as macOS's events do: at position, by delta rather than the move from the last
// position. Delta alone is a move that leaves the position, as while the cursor is locked.
void cog_input_mouse_motion(cog_vec2 position, cog_vec2 delta);
void cog_input_mouse_delta(cog_vec2 delta);
// A turn of the wheel, precise where the system says it comes from a precise device, such as a trackpad.
void cog_input_mouse_wheel(cog_vec2 notches, bool precise);
// Whether a turn holds a fraction of a notch on either axis: precise, where the system does not tell.
bool cog_input_wheel_turned_a_fraction(cog_vec2 notches);
void cog_input_text(const char *utf8); // committed text, not NULL; its control characters, C0, DEL and C1, dropped
// The IME's composition, whole, not NULL, "" for none: its caret or selected range in bytes, each clamped to the text
// and moved back to the start of the character it falls in, start to end at most. A change from the last is listed.
void cog_input_composition(const char *utf8, uint32_t start, uint32_t end);

// Fingers by the system's id, which names one only while it is down: a down with the id of a finger down moves it, and
// a move or up with an id none down has does nothing. Positions are window pixels.
void cog_input_touch_down(uint64_t id, cog_vec2 position);
void cog_input_touch_move(uint64_t id, cog_vec2 position);
void cog_input_touch_up(uint64_t id);
void cog_input_touch_cancel(uint64_t id); // the system cancelled it, as a gesture taking it: lifted, listed as a cancel

void cog_input_release_all(void); // the window lost focus: every key, button and finger down goes up, gamepads' too;
                                  // the buttons and fingers listed as cancels
void cog_input_snapshot(void);         // the update's thread, as each update starts

// What a layout types on a key, UTF-8 and terminated, upper-cased as on its cap: "" for nothing.
typedef char cog_key_label[16];

// The main thread's: what the current layout types on each key, COG_KEY_COUNT of them, read as the system starts and
// whenever its layout changes, for the next snapshot. Only the letters, digits, Space and punctuation take their
// label from the layout, and none that is empty or starts with a space or a control: the others, and every key until
// then, give the US name every system shares.
void cog_input_labels(const cog_key_label *labels);

// Whether key or button is in its enum's range; if not, fails call.
bool cog_key_ok(const char *call, cog_key key);
bool cog_mouse_button_ok(const char *call, cog_mouse_button button);

// Gamepads. Each system's backend tells the shared slots of its pads on the main thread: a pad connected takes the
// lowest free slot, its buttons are recorded as keys are and its axes as they are given, and its disconnection frees
// the slot, releasing every button it held and zeroing its axes. A connection and a disconnection each record an event
// delivered at the next update. platform_api->gamepad_rumble hands a slot's pad its rumble on the main thread at the
// next frame.

// A pad's motors: low- and high-frequency strengths from 0 to 1, for seconds, 0 or more; device is the backend's own,
// as given at the pad's connection.
typedef void (*cog_gamepad_rumble_fn)(void *device, float low, float high, float seconds);

// Connects a pad of family named name, UTF-8, cut to its first 127 bytes at a character's boundary, NULL reading as "".
// rumble drives its motors, NULL for a pad without them. Its slot, or COG_GAMEPAD_COUNT with all four taken, when the
// pad is left out: it stays out until the backend connects it again, as it may once a slot is freed.
uint32_t cog_input_gamepad_connect(const char *name, cog_gamepad_family family, cog_gamepad_rumble_fn rumble,
                                   void *device);
// Whether a slot is free, so that a backend need not describe a pad left out.
bool cog_input_has_free_gamepad_slot(void);
// Connects into slot a pad no system has, a test's or an agent's, named "" and without motors. False, doing nothing,
// when slot has a pad already.
bool cog_input_gamepad_inject(uint32_t slot, cog_gamepad_family family);
// Whether slot's pad is such a one: a backend knows its own by their slots, so an injection leaves those alone.
bool cog_input_is_gamepad_injected(uint32_t slot);
// Each does nothing when slot has no pad, set_family giving false.
bool cog_input_gamepad_set_family(uint32_t slot, cog_gamepad_family family);
void cog_input_gamepad_disconnect(uint32_t slot);
void cog_input_gamepad_button(uint32_t slot, cog_gamepad_button button, bool down);
void cog_input_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value); // raw: sticks -1..1, triggers 0..1

// Whether slot, button or axis is in its range; if not, fails call.
bool cog_gamepad_slot_ok(const char *call, uint32_t slot);
bool cog_gamepad_button_ok(const char *call, cog_gamepad_button button);
bool cog_gamepad_axis_ok(const char *call, cog_gamepad_axis axis);

// ---- The window (architecture.md, Window)

// The setters record the changes asked, from any thread, and the window's setters
// ask for the window, the cursor's and text input's do not. The system's begin_frame opens it on the main thread at the
// start of the next frame and applies the changes asked later, through cog_window_begin_frame, and reports the window's
// state whenever that changes with cog_window_report. As updates start, the main thread takes the snapshot they read,
// so platform_api->is_window_created reads true from the first update after the window opened, and the getters give the
// state the system reported last.

// The changes asked since the last take, each the last value set.
typedef struct cog_window_changes {
    const char *title; // NULL when not set; lives until the next take
    cog_size size;     // in pixels; {0, 0} when not set
    cog_size min_size; // likewise
    bool resizable_set, resizable;
    bool fullscreen_set, fullscreen;
    // The orientations the window may turn to, on mobile; ignored on desktop and the web.
    bool orientation_set;
    cog_orientation orientation;
    // The cursor over the window. A lock is held only while the window has focus: one asked without it waits for it.
    // A focus loss reported asks the lock off, so a lock asked before it is let go.
    bool cursor_set;
    cog_cursor cursor;
    bool cursor_visible_set, cursor_visible;
    bool cursor_locked_set, cursor_locked;
    // Text input's kind, on while a text field is edited; COG_TEXT_INPUT_OFF until asked.
    bool text_input_set;
    cog_text_input text_input;
    // The candidates' place: the field's line in window pixels, and the caret in from its left edge; set only where it
    // differs from the last set.
    bool text_input_area_set;
    cog_rect text_input_area;
    float text_input_caret_x;
} cog_window_changes;

// The window's state the getters read.
typedef struct cog_window_state {
    cog_size size; // the content's, in pixels
    bool fullscreen;
    bool focused;
    bool minimized;
    float scale;        // the display's scale factor: pixels per point
    cog_rect safe_area; // in pixels; the whole window on desktop
    cog_rect keyboard_area; // in pixels, the on-screen keyboard's; empty where there is none, or it is hidden
} cog_window_state;

// The main thread's, at step 1. Once a setter has been called and while the window is not open, calls the system's
// open with the changes asked so far, the size and resizability always set, to the defaults where the game set none;
// without gfx, none opens. open makes the window and gives NULL, or why it could not; then the engine cannot go on, so
// this fails it with the reason (core_api->fail_engine). Once the window is open, calls apply with the changes asked
// since, if any.
void cog_window_begin_frame(const char *(*open)(const cog_window_changes *), void (*apply)(const cog_window_changes *));
// As cog_window_begin_frame, for a window that stands for none of the system's: it opens without gfx too, and the state
// it opens in records no event, whatever cog_test_begin reported before.
void cog_window_begin_virtual_frame(const char *(*open)(const cog_window_changes *),
                                    void (*apply)(const cog_window_changes *));
bool cog_window_is_open(void);  // the main thread's
void cog_window_snapshot(void); // the main thread's, while no update runs: takes the state updates read

// The main thread's: the window's state as it now is, for the next snapshot. From the second report on, a size or a
// focus unlike the last reported records a resize or a focus event, and a focus lost releases the input still down, so
// each system reports whenever its window may have changed and a test's injections report the state they make.
void cog_window_report(const cog_window_state *state);

// Rect, in window pixels, its edges rounded to whole pixels and cut to a window size pixels across: empty where none of
// it lies in the window, as an on-screen keyboard's area hidden below it.
cog_rect cog_window_cut_rect(cog_size size, cog_rect rect);

// The display the window is on, or the main display when there is no window, which the display getters read.
typedef struct cog_display_state {
    cog_size size;      // in pixels
    float refresh_rate; // in Hz
} cog_display_state;

// The main thread's: the display as it now is, for the next snapshot. Each system reports it as its engine starts and
// whenever the display may have changed: the window opened or moved to another display, or the display's mode changed.
// Until then, the getters give zeros.
void cog_display_report(const cog_display_state *display);

// The main thread's: the state reported last, which the surface's size follows and render reads, nothing rendering
// while minimised.
const cog_window_state *cog_window_reported(void);

// The main thread's: whether the system holds the cursor's lock, as platform_api->is_cursor_locked reads it from the
// next snapshot.
void cog_window_report_cursor_locked(bool locked);

// For tests: while set, opening the window fails, giving this reason, without calling the system's open.
extern const char *cog_window_failure;

// ---- Files (architecture.md, Files)

// The writes and removes the file space has started that their file systems have not completed, those the game
// closed while pending included: suspending waits until none is left.
uint32_t cog_file_writes_in_flight(void);

// Waits until no write or remove is in flight. Where the main thread runs background work, it runs its items meanwhile,
// by cog_hooks.clock, as frames do, for the disk file systems' and the game's own to complete them. On the web, whose
// browser completes the read-write disk's writes only once the game gives control back, a test's step waits for its
// frames once those are all that is left, and elsewhere it leaves them to the browser then.
void cog_file_wait_for_writes(void);

// Whether both of size's sides are more than 0; if not, fails call: for the window's sizes and a test's.
bool platform_size_ok(const char *call, cog_size size);

// Whether path may name a file or a mount: not NULL, not absolute, without "..". If not, it fails call with the reason.
bool platform_fs_check_path(const char *call, const char *path);

// Why the path, not NULL, may not name a file or a mount, such as "paths may not contain \"..\"", or NULL when it may:
// for a failure found later, which starts with the path or id.
const char *platform_fs_get_path_problem(const char *path);

// A file system of reader's callbacks, as fs_api->create makes, that is a pack file system: packs' own reads
// skip it.
cog_fs cog_fs_create_pack_reader(const cog_fs_reader *reader, void *payload);

// A native disk's file systems, as platform_fs_create and platform_fs_rw_create make them, whose files a pack can reach
// by their paths on the disk: a pack file system's own read asks locate in read's place, which completes it as read
// does, its data the file's full path, NUL-terminated, and not the file's bytes.
typedef void (*cog_fs_locate_fn)(void *payload, cog_fs_request request, const char *path);
cog_fs cog_fs_create_disk_reader(const cog_fs_reader *reader, cog_fs_locate_fn locate, void *payload);
cog_fs_rw cog_fs_rw_create_disk_writer(const cog_fs_writer *writer, cog_fs_locate_fn locate, void *payload);

// A pack file system's own read of its pack: fs_api->read past every pack file system, so packs never wait
// on each other, that calls settled once it is ready, not found or failed. A ready one's data is the pack's bytes, or
// where located its full path on a native disk. settled runs without the file space's lock, on the thread that settled
// it, which may be inside this call, but a background job item's where located; it may close the file. 0 for a path
// fs_api->read refuses.
typedef void (*cog_pack_settled_fn)(void *payload, cog_file file, bool located);
cog_file cog_file_read_pack(const char *path, cog_pack_settled_fn settled, void *payload);

// Completes request, a read, with data, from core_api->alloc or empty, which the file space frees where it would release
// it: a file system's whose reads each hand over bytes of their own, and whose release is never asked for them.
void cog_fs_complete_read_owned(cog_fs_request request, cog_bytes data);

// ---- Disks (architecture.md, Files: Disk roots)

// The disk file systems, base/native/disk.c's, and the web's base/web/disk.c's, as files' api has them.
cog_fs platform_fs_create_disk(const char *root);
cog_fs_rw platform_fs_rw_create_disk(const char *app_name, const char *root);

// The res files of the folders the game and its plugins carry, cog_plugin_get_files' looked up at each operation, read,
// stated and listed as one read-only file system (architecture.md, Files a plugin carries): base/native/disk.c's, and
// the web's, 0, since no folder is looked in there.
cog_fs cog_fs_create_registered(void);

// What the disks are made with and answer through: the file space's, files.c's, as files' api has them.
cog_fs platform_fs_create(const cog_fs_reader *reader, void *payload);
cog_fs_rw platform_fs_rw_create(const cog_fs_writer *writer, void *payload);
void platform_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data);
void platform_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
void platform_fs_complete_list(cog_fs_request request, cog_fs_result result, const cog_fs_entry *entries, uint32_t count);
void platform_fs_complete(cog_fs_request request, cog_fs_result result);

// The disk file systems' folders (architecture.md, Files: Disk roots), each system's own, from core_api->alloc, in UTF-8 with
// "/" between names and without a trailing slash: the folder the game's files ship in, and the OS's per-user data
// folder, which the apps' folders sit in. NULL when the system cannot tell, failing call with why.
char *cog_disk_files_folder(const char *call);
char *cog_disk_user_folder(const char *call);

// The disk file systems' system calls, each system's own, on full, a disk's folder joined with a path the game gave by
// "/". Each answers COG_FS_OK when done, COG_FS_NOT_FOUND when a name in full is missing, or COG_FS_ERROR, and gives
// the system's reason in reason unless done.

constexpr size_t cog_disk_reason_size = 256;

// The file's bytes into *bytes, from core_api->alloc and NULL when empty, and their count into *size. A folder fails.
// native/disk.c's, over the calls below.
cog_fs_result cog_disk_read_file(const char *full, void **bytes, size_t *size, char reason[cog_disk_reason_size]);

// What tells a file that was changed or replaced from the one it was: its size, and its time of modification in the
// system's own units.
typedef struct cog_disk_stamp {
    uint64_t size, modified;
} cog_disk_stamp;

// A file open for reading: a descriptor, or Windows' handle.
typedef struct cog_disk_file {
    intptr_t handle;
} cog_disk_file;

// Opens the file into *file, which cog_disk_close_file closes, with its stamp in *stamp. A folder fails.
cog_fs_result cog_disk_open_file(const char *full, cog_disk_file *file, cog_disk_stamp *stamp,
                                 char reason[cog_disk_reason_size]);

// size bytes of file from offset into bytes, and into *got how many it had, fewer where it ends first.
cog_fs_result cog_disk_read_open_file(cog_disk_file file, uint64_t offset, void *bytes, size_t size, size_t *got,
                                      char reason[cog_disk_reason_size]);

void cog_disk_close_file(cog_disk_file file);

cog_fs_result cog_disk_stat_file(const char *full, cog_fs_entry *info, char reason[cog_disk_reason_size]);

// The folder's entries into *entries, from core_api->alloc, their names in the calling thread's arena, and their count into
// *count. A name gone while it is listed, or a link to nothing, is left out.
cog_fs_result cog_disk_list_folder(const char *full, cog_fs_entry **entries, uint32_t *count,
                                   char reason[cog_disk_reason_size]);

// Makes the file full, which must not exist, holding data flushed to the disk; not found when its folder is missing.
// Leaves no file when it fails.
cog_fs_result cog_disk_write_new_file(const char *full, cog_bytes data, char reason[cog_disk_reason_size]);

// Renames the file from to the name to, replacing a file there.
cog_fs_result cog_disk_rename_file(const char *from, const char *to, char reason[cog_disk_reason_size]);

// Removes the file full, or the folder full when it is empty.
cog_fs_result cog_disk_remove_file(const char *full, char reason[cog_disk_reason_size]);

// Makes the folder full where it can; the write that follows reports what could not be made.
void cog_disk_make_folder(const char *full);

// The process's id, which the hidden file a write goes to carries in its name.
unsigned long cog_disk_process_id(void);

// Why a disk's root, app name or path may not be name on this system, such as "may not contain ...", or NULL. Windows
// reads "\" as a separator and ":" as a drive or a stream, so either would lead out of a disk's folder.
const char *cog_disk_path_problem(const char *name);

// POSIX's: the folder under, such as "Library/Application Support", in the user's home, HOME or else the user
// database's, from core_api->alloc and without a trailing slash; NULL when neither gives a home, failing call.
char *cog_disk_home_folder(const char *call, const char *under);

// Whether every name of full past its first from bytes, those the game gave, matches the one on disk exactly. A name
// the system cannot look up, such as a missing one, leaves the operation to find out. Each system's own: Apple's and
// Windows' disks ignore case.
bool cog_disk_same_case(char *full, size_t from);

// folder and name joined by a slash, or folder alone for an empty name, from core_api->alloc: native/disk.c's.
char *cog_disk_join(const char *folder, const char *name);

// The path of a file in the index-th part of the registered folders, every folder's in turn, its all/, <os>/ and
// <os>-<cpu>/: path under the part's folder kind, "res" or "lib", from core_api->alloc; NULL past the last. *checked is
// where in it the names cog_disk_same_case checks start, the part's own included. base/native/registered.c's.
char *cog_registered_join(uint32_t index, const char *kind, const char *path, size_t *checked);

#if defined(__APPLE__)
// Apple's, base/apple/disk.c's. The folder the executable at path executable ships in_contents in, "Resources" or
// "Frameworks", from core_api->alloc: that folder of a macOS bundle's Contents when executable lies in its
// Contents/MacOS, else executable's folder, as an iOS bundle has it.
char *cog_apple_get_shipped_folder(const char *executable, const char *in_contents);

// The folder cogtool puts this process's libraries in, as cog_disk_files_folder gives its files'.
char *cog_apple_find_library_folder(const char *call);
#endif

#if defined(_WIN32)
// Windows', base/windows/disk.c's. path, UTF-8 with "/" between names, as the system's: "\" between names, and none
// empty nor ".", which the prefix leaves as they are; a path from a drive after "\\?\", and one from a share,
// "//server/share", after "\\?\UNC". From core_api->alloc; NULL when path is not UTF-8, with why in reason.
wchar_t *cog_windows_widen_path(const char *path, char reason[cog_disk_reason_size]);

// The system's reason for error, a GetLastError.
void cog_windows_describe_error(unsigned long error, char reason[cog_disk_reason_size]);
#endif

#if defined(__ANDROID__)
// ---- Android's disks (architecture.md, Files: Disk roots)

// Gives the disks an app's files: the application context's asset manager, which outlives every disk, the APK's path and
// the internal data path, both copied, each NULL where it could not be read. An app's start gives them before main(), so
// every thread reads them unchanged. Until then, as in a plain executable, the disks are the executable's folder.
// base/android/disk.c's, as are the rest but the assets'.
struct AAssetManager;
void cog_android_set_app_files(struct AAssetManager *assets, const char *apk, const char *internal_data);

// Whether an app's files were given, so the read-only disk is the APK's assets.
bool cog_android_has_app_files(void);

// The asset manager and the APK's path given; NULL where none was.
struct AAssetManager *cog_android_asset_manager(void);
const char *cog_android_apk_path(void);

// The read-only disk over the APK's assets at root, a path under assets/ that fs_api->create_disk has checked:
// base/android/assets.c's, as is the index below.
cog_fs cog_android_assets_create(const char *root);

// The folder index the assets' disk stats and lists from, made from an APK's zip directory: every file under assets/
// by its path there, with its exact size, and every folder above one. A path that is empty, absolute, holds ".." or
// an empty name, a folder's own entry, and a second entry for one path are left out.
typedef struct cog_android_asset_index cog_android_asset_index;

// The index of the zip whose size bytes are at zip, from core_api->alloc; NULL when they hold no zip directory, with why in
// reason.
cog_android_asset_index *cog_android_asset_index_make(const void *zip, size_t size,
                                                      char reason[cog_disk_reason_size]);
void cog_android_asset_index_free(cog_android_asset_index *index);

// What is at path, "" being assets/ itself, a folder: COG_FS_OK, or COG_FS_NOT_FOUND.
cog_fs_result cog_android_asset_index_stat(const cog_android_asset_index *index, const char *path, cog_fs_entry *info);

// The folder path's entries, sorted by name, into *entries, from core_api->alloc, their names inside the index, and their
// count into *count: COG_FS_OK, or COG_FS_NOT_FOUND where path is no folder.
cog_fs_result cog_android_asset_index_list(const cog_android_asset_index *index, const char *path,
                                           cog_fs_entry **entries, uint32_t *count);
#endif

// ---- Libraries (architecture.md, Libraries loaded at run time)

// platform_api's, from any thread: base/library.c's, as are cog_library_find and cog_library_get_symbol on the web and
// iOS, which load none.
void *platform_library_load(const char *name);
void *platform_library_get_symbol(void *library, const char *name);

// The room a system's reason for not loading a library takes: longer than a disk's, since macOS's lists what it tried.
constexpr size_t cog_library_reason_size = 1024;

// The library named name, a file's name, from where cogtool puts libraries, else from the registered folders' lib; NULL
// where neither gives it, logged, or where two registered ones have it, which fails the call. base/native/library.c's.
void *cog_library_find(const char *name);

// Each system's own: the library at path, a full path, or in an Android app a name its loader looks up in the APK; NULL
// with the system's reason in reason.
void *cog_library_open(const char *path, char reason[cog_library_reason_size]);

// Each system's own: what library exports as name, or NULL.
void *cog_library_get_symbol(void *library, const char *name);

#if defined(__wasm__)
// ---- The web's entry points (architecture.md, Entry points), base/web/run.c's, which cog.js calls whatever
// implementation runs: cog_web_start, which runs main, and the frames below. An implementation's run or test_run names
// one of what follows, so a static link brings them along with it.

// For cog_run: cog.js's, which, once main returns, calls cog_web_frame on every animation frame, rather than ending the
// game with main's exit code.
COG_JS("start_frames") void cog_web_start_frames(void);

// cog.js's, on every animation frame while it returns true: calls cog_web_run_frame, and once the game has quit, ends the
// loop with cog_web_end_loop, as cog_run ends it natively, and returns false.
bool cog_web_frame(void);

// What an animation frame runs, false once the game has quit: cog_loop_frame, unless an implementation's run puts in
// place what paces its own frames, which runs none where none is due.
extern bool (*cog_web_run_frame)(void);

// What ends cog_run's loop: cog_loop_stop, unless an implementation's run puts in place what ends its own devices too.
extern void (*cog_web_end_loop)(void);

// For cog_test_run, before its body, once cog_loop_open_offscreen has asked gfx for its device: waits for the browser's
// frames until gfx has it, so that the body starts with it, as natively. Nothing where a test put its own acquire in
// place, or there is no gfx.
void cog_web_wait_for_offscreen_device(void);

// ---- The web's test steps (architecture.md, Testing), base/web/frame.c's over its frame.js

// cog.js's, through JSPI: suspends the game until the browser's next animation frame. Without JSPI, it traps.
COG_JS("wait_for_frame") void cog_web_wait_for_frame(void);

// As each step of cog_test_run begins, before the implementation's own step 1: waits for the browser's next animation
// frame, and for further ones until the disks' operations it still has are answered, those begun before cog_test_run
// or left by the step a visibility change ran.
void cog_web_wait_for_test_step(void);

// For the writes the browser completes once the game gives control back: where items may wait (cog_web_let_items_wait),
// waits for the browser's next animation frame and returns true; elsewhere, in cog_run's frames or the step a visibility
// change runs, returns false at once, since nothing can wait there.
bool cog_web_wait_for_frame_in_test(void);

// The web's disks, base/web/disk.c's. Given true, each operation started from then on is a background job's item, as
// the native disks' are, rather than handed to the browser at the call, until given false: a platform's cog_test_run
// sets it while it runs, so that loads take the steps they take natively.
void cog_web_disk_use_jobs(bool use);

// core's part of cog.js's: whether such an item may suspend the game through JSPI until the browser answers, and what
// sets it, false at first. A platform lets items wait in cog_test_run's body and its steps, so that what a step asks is
// answered in it, as natively, but not in the step a visibility change runs, nor under cog_run, which nothing can
// suspend.
COG_JS("may_items_wait") bool cog_web_may_items_wait(void);
COG_JS("let_items_wait") void cog_web_let_items_wait(bool may);

// The disks' operations handed to the browser and not yet answered, and the read-write disk's writes and removes among
// them.
uint32_t cog_web_disk_operations_in_browser(void);
uint32_t cog_web_disk_writes_in_browser(void);
#endif

// ---- Packs (architecture.md, Files: Pack files)

// The pack format's reader, pack_format.h's format, for memory packs and pack file systems, and for cogtool's writer to
// be checked against.

// A pack's table of contents// A pack's table of contents, sorted by path bytes.
typedef struct cog_pack_toc {
    cog_pack_file *files; // from core_api->alloc; core_api->free frees it
    uint32_t count;
} cog_pack_toc;

// Reads into *toc the table of contents of a pack of pack_size bytes from start, its first bytes, which hold its header
// and its table whole where the pack does, and which *toc points into. False when the pack is malformed, with *toc
// empty and the reason in reason: no pack's header; truncated; a table longer than its files take; an offset or size
// past its end; a path empty, starting or ending with "/", with an empty component, "..", or a NUL byte; a path twice;
// or a path that is a file and a directory both.
bool cog_pack_read(cog_bytes start, uint64_t pack_size, cog_pack_toc *toc, char reason[cog_pack_reason_size]);

// ---- The api (architecture.md, Plugins): the functions an implementation puts in platform's api from base, each named
// platform_ and its field, in the struct's order, but for those above: the queue, the loop's time and frames, the
// tests' calls and the size check. Platform's own code calls them directly; every other module through platform_api,
// src/platform/api.h's.
void platform_quit(void);
void platform_on_update(cog_update_fn fn, void *payload);
void platform_on_render(cog_render_fn fn, void *payload);
void platform_set_update_rate(float rate, float max_lag);
void platform_set_window_title(const char *title);
void platform_set_window_size(cog_size size);
void platform_set_window_min_size(cog_size size);
void platform_set_window_resizable(bool resizable);
void platform_set_window_fullscreen(bool fullscreen);
void platform_set_window_orientation(cog_orientation orientation);
bool platform_is_window_created(void);
cog_size platform_get_window_size(void);
bool platform_is_window_fullscreen(void);
cog_rect platform_get_window_safe_area(void);
void platform_set_cursor(cog_cursor cursor);
cog_cursor platform_get_cursor(void);
void platform_set_cursor_visible(bool visible);
void platform_set_cursor_locked(bool locked);
bool platform_is_cursor_locked(void);
cog_size platform_get_display_size(void);
float platform_get_display_refresh_rate(void);
void platform_on_window_close(cog_event_fn fn, void *payload);
void platform_on_window_resize(cog_window_resize_fn fn, void *payload);
void platform_on_window_focus(cog_window_focus_fn fn, void *payload);
void platform_on_app_suspend(cog_event_fn fn, void *payload);
void platform_on_app_resume(cog_event_fn fn, void *payload);
void platform_on_app_low_memory(cog_event_fn fn, void *payload);
bool platform_has_window_focus(void);
bool platform_is_window_minimized(void);
float platform_get_window_scale(void);
bool platform_is_key_down(cog_key key);
bool platform_is_key_pressed(cog_key key);
bool platform_is_key_released(cog_key key);
bool platform_is_key_repeated(cog_key key);
const char *platform_key_get_label(cog_key key);
bool platform_is_mouse_button_down(cog_mouse_button button);
bool platform_is_mouse_button_pressed(cog_mouse_button button);
bool platform_is_mouse_button_released(cog_mouse_button button);
cog_vec2 platform_get_mouse_position(void);
cog_vec2 platform_get_mouse_delta(void);
cog_vec2 platform_get_mouse_wheel(void);
const cog_touch *platform_get_touches(uint32_t *count);
void platform_set_touch_drives_mouse(bool enabled);
const cog_input_event *platform_get_input_events(uint32_t *count);
bool platform_is_gamepad_connected(uint32_t slot);
const char *platform_gamepad_get_name(uint32_t slot);
cog_gamepad_family platform_gamepad_get_family(uint32_t slot);
bool platform_is_gamepad_button_down(uint32_t slot, cog_gamepad_button button);
bool platform_is_gamepad_button_pressed(uint32_t slot, cog_gamepad_button button);
bool platform_is_gamepad_button_released(uint32_t slot, cog_gamepad_button button);
float platform_gamepad_get_axis(uint32_t slot, cog_gamepad_axis axis);
void platform_gamepad_rumble(uint32_t slot, float low, float high, float seconds);
void platform_on_gamepad_connect(cog_gamepad_fn fn, void *payload);
cog_platform_info platform_get_platform_info(void);
double platform_clock(void);
cog_size platform_window_reported_size(void);
void platform_event_record(cog_event_fn fn, void *payload);

// Files' api, fs.c's, which every plugin of platform registers beside platform's own: its functions are base's, each
// named platform_fs_ and its field, those here and those above, and core's core_resource_read.
void cog_platform_register_fs(void);
cog_fs platform_fs_create_memory(cog_bytes pack);
cog_fs platform_fs_create_pack(const char *path);
void platform_fs_destroy(cog_fs fs);
void platform_fs_rw_destroy(cog_fs_rw fs);
void platform_fs_mount_read_only(cog_fs fs, const char *mount_path, int32_t priority);
cog_fs platform_fs_get_default(void);
void platform_fs_mount_read_write(cog_fs_rw fs, const char *mount_path, int32_t priority);
void platform_fs_unmount(cog_fs fs);
void platform_fs_rw_unmount(cog_fs_rw fs);
cog_file platform_fs_read(const char *path);
cog_file platform_fs_stat(const char *path);
cog_file platform_fs_list(const char *path);
cog_file platform_fs_write(const char *path, cog_bytes data);
cog_file platform_fs_remove(const char *path);
cog_file_state platform_fs_poll(cog_file file);
cog_bytes platform_fs_get_data(cog_file file);
cog_fs_entry platform_fs_get_info(cog_file file);
const cog_fs_entry *platform_fs_get_entries(cog_file file, uint32_t *count);
void platform_fs_close(cog_file file);

// ---- Text input's api, which each implementation registers beside its own (text_input.c): the kind, the candidates'
// place and the keyboard's area are window.c's, the text and the composition input.c's
void platform_set_text_input(cog_text_input kind);
void platform_set_text_input_area(cog_rect area, float caret_x);
const char *platform_get_text_input(void);
cog_text_composition platform_get_text_composition(void);
cog_rect platform_get_keyboard_area(void);

// Registers these under COG_TEXT_INPUT_API.
void cog_platform_register_text_input(void);

#endif // COG_PLATFORM_BASE_H
