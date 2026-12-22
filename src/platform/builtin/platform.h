// platform's private header: what platform offers the other modules and each system's driver of the main loop.

#ifndef COG_PLATFORM_H
#define COG_PLATFORM_H

#include "cog.h"

#include <stddef.h>
#include <stdint.h>

// The main loop (architecture.md, Main loop and Threading). Each system's driver runs cog_loop_frame on the main
// thread, once per display frame: cog_run's own loop while windowless, the display link, requestAnimationFrame. A
// frame runs the four steps:
//
// 1. The system's low-memory warning asked for, where it has to be (cog_system_poll_low_memory); then
//    cog_hooks.begin_frame: pending window changes, the window made if needed, events processed and input recorded.
// 2. The work queued with platform_loop_queue, in order; then, where the main thread runs background work
//    (cog_job_is_background_on_main), its items within the budget, by cog_hooks.clock.
// 3. Unless an update is running or the window is minimised: the target from cog_hooks.acquire, the render callback
//    given it, then cog_hooks.present. With no target, as when windowless, nothing renders.
// 4. Unless an update is running: the updates due by cog_hooks.clock, in one job on a worker, or inline where there
//    are no workers, the events recorded before it delivered at its start, each update given the input snapshot, the
//    debug shapes' clear and the resource progress event first and followed by the high-priority items it left. With
//    no update callback, a job runs only to deliver events.
//
// A frame asked to suspend runs the last update in place of steps 3 and 4, and from then on frames run neither until
// the resume (see cog_loop_suspend).
//
// Update k falls due at k steps of 1/rate seconds after the loop started, counted from there rather than from summed
// sleeps, so late frames and slow updates are caught up; beyond max_lag's worth of updates, those owed are dropped.

// The hooks a frame calls. The system's window, events, input and surface code fills them before the loop starts, its
// acquire and present the loop's below, and tests put a fake clock and surface in their place: with a fake acquire, the
// window opens without gfx's device and surface. NULL does nothing, and acquire's NULL renders nothing.
typedef struct cog_loop_hooks {
    double (*clock)(void);              // the loop's time, in seconds: core_api->get_time unless replaced
    void (*begin_frame)(void);          // step 1
    cog_gfx_texture (*acquire)(void);   // step 3: this frame's target, or 0 to render nothing this frame
    void (*present)(void);              // step 3, after the render callback: submits and presents
} cog_loop_hooks;

extern cog_loop_hooks cog_hooks;

// The modules cog_run and cog_test_run reach, through the registry alone (architecture.md, Plugins). Core and platform
// are registered, since src/platform/run.c checked them before it called platform_run or platform_test_run.
//
// The registered gfx, got from the registry and kept once found, from any thread: NULL where the game composed none,
// when cog_run and cog_test_run run headless, no window opening (cog_window_begin_frame) and nothing rendering. audio
// and scene are the loop's own: without audio, there is no audio device; without scene, the default render draws
// nothing and there are no debug shapes.
const cog_gfx_api *cog_loop_gfx_get(void);

// cog_hooks' acquire and present where no test put its own in place: the window's or the offscreen target's frames,
// through cog_loop_gfx_get's. Without gfx, acquiring gives 0 and presenting does nothing.
cog_gfx_texture cog_loop_acquire_window(void);
void cog_loop_present_window(void);
cog_gfx_texture cog_loop_acquire_offscreen(void);
void cog_loop_present_offscreen(void);

// For the system's window code once its window has opened: gfx's device and surface on window, unless a test put its
// own acquire in place or there is no gfx; and its surface let go, keeping the device, where there is one.
void cog_loop_open_window(const cog_gfx_window *window);
void cog_loop_drop_surface(void);

// For an offscreen cog_test_run: gfx's device and the target of pixels' size, unless a test put its own acquire in
// place or there is no gfx. True when it asked gfx for them, so a system whose device comes later waits for it.
bool cog_loop_open_offscreen(cog_size (*pixels)(void));

// Starts the loop: logs cog's version, counts updates from cog_hooks.clock's time, and starts audio's mix. Called
// once, before the first frame, by cog_run.
void cog_loop_start(void);

// Runs one frame on the main thread. False once the engine has quit, when it runs nothing.
bool cog_loop_frame(void);

// Waits for the running update job, if any, to finish: for tests' steps, and for cog_run as it ends.
void cog_loop_wait_for_update(void);

// platform_api->test_step's frame, its steps in the order a test reads them: step 1 and the queued work; the updates due before
// cog_hooks.clock's time, not one falling at it, started and waited for, so a step advancing over n slots runs n; the
// work they queued; the background items within the budget; then, unless the engine has quit, render and present,
// drawing what the updates left. False once the engine has quit, returned once the writes in flight have completed;
// it then runs nothing else.
bool cog_loop_step(void);

// For a driver without a display to pace it: when the next frame has something to do, by cog_hooks.clock, and the
// word that moves when that changes sooner, as when an update ends or the game quits. A driver reads the word, then
// the time, and sleeps until either changes, as cog_loop_sleep does.
double cog_loop_next_frame_time(void);
extern volatile uint32_t cog_loop_signal;

// Sleeps until the next frame has something to do, or the signal moves. Native only: nothing sleeps on the web.
void cog_loop_sleep(void);

// Queues fn to run on the main thread at step 2 of the next frame, after the work queued before it, with a copy of
// size bytes from data, aligned for any C type; the copy lives until fn returns. From any thread: resource uploads
// and their updates, and whatever else belongs on the main thread. Work queued before cog_run is applied in its first
// frame, before the first update and render.
void platform_loop_queue(void (*fn)(void *data), const void *data, size_t size);

// Ends the loop as cog_run and cog_test_run end, on the main thread: waits for the running update and the writes in
// flight, then lets go of what the engine held while it ran, as keep-awake and audio's mix, waits for the GPU's
// submitted work, as gfx_api->wait_for_gpu does, and calls cog_test_end.
void cog_loop_stop(void);

// The app's lifecycle (architecture.md, Window events and lifecycle), as each system reports it.
//
// cog_loop_suspend, the main thread's, asks the next frame or step to suspend, unless suspended or asked already. That
// frame waits for a running update, then runs one last update in place of those due, the events recorded delivered at
// its start with suspend last, and waits for it and for the writes in flight, as cog_file_wait_for_writes does. From
// then on frames run no update and no render, and the events recorded wait for the resume. A system whose app stops
// once its callback returns runs that frame from the callback.
void cog_loop_suspend(void);

// The main thread's: once suspended, records resume ahead of the events waiting, and counts the updates due from now
// on, so the time suspended is neither caught up nor counted in platform_loop_time. Otherwise, it does nothing.
void cog_loop_resume(void);

// From any thread, as the system warns that memory is low: the next frame records the low-memory event, as queued work.
void cog_loop_low_memory(void);

// The main thread's, or an update's: cog_hooks.clock's time less the time spent suspended, which the scene clocks
// advance by from update to update.
double platform_loop_time(void);

// The main thread's: the frames and steps begun so far, each counted as it begins.
uint64_t platform_loop_frames(void);

// ---- Platform info and device (architecture.md, Platform info and device). device.c holds what every system
// shares: the strings' storage, the GPU fields, the locale tag's form, the arguments' checks, and the device calls
// queued to the main thread. Each system answers the cog_system_ calls in files of its own.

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

// Each system's, from any thread: fills *info, all zero when given, as the first platform_api->get_platform_info asks.
void cog_system_read_info(cog_system_info *info);

// The locale tag's form, every system's, made in place: the system's name up to any encoding or modifier, "_" made
// "-", so "en_US.UTF-8" and "en-US" both give "en-US"; "C" and "POSIX", which name no language, give "".
void cog_locale_make_tag(char *locale);

// Each system's, from any thread: the RAM available now, in bytes; 0 when it cannot tell.
uint64_t cog_system_ram_available(void);

// Each system's, on the main thread: opens url, not NULL nor empty, in the system browser, logging why it could not.
void cog_system_open_url(const char *url);

// Each system's, on the main thread: holds the screen awake, or lets it sleep as the OS would; called again with the
// same value, does nothing.
void cog_system_keep_awake(bool awake);

// Each system's, on the main thread: vibrates, the arguments checked; nothing where there is no vibration.
void cog_system_vibrate(float strength, float seconds);

// Each system's, on the main thread, as each frame and step begins: where the system's low-memory warning has to be
// asked for, asks it, calling cog_loop_low_memory as memory turns low; nothing where the warning comes unasked.
void cog_system_poll_low_memory(void);

// Where platform_api->open_url's URL goes, on the main thread: cog_system_open_url unless a test puts its own in place.
extern void (*cog_url_opener)(const char *url);

// The main thread's, as the engine starts and stops, from cog_loop_start and cog_loop_stop: keep-awake taken, as the
// game wants it, and let go.
void cog_device_start(void);
void cog_device_stop(void);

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

// Whether cog_test_run runs: from cog_test_begin to cog_test_end.
bool cog_test_is_running(void);

// Calls body with payload, letting it step; its exit code.
int cog_test_body(cog_test_fn body, void *payload);

// Whether cog_test_run's desc asked for no_audio, so that cog_loop_start starts the mix without a device: false under
// cog_run.
bool cog_test_no_audio(void);

// platform_api's test calls: the step, the device loss asked of the registry's gfx, from any thread and under cog_run
// too, the injected events, and the check of the body, each failing its field's call, as platform_api->test_step,
// outside the body.
bool platform_test_body_ok(const char *call);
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
void platform_test_gamepad_connect(uint32_t slot);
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

// Connects a pad named name, UTF-8, cut to its first 127 bytes at a character's boundary, NULL reading as "". rumble
// drives its motors, NULL for a pad without them. Its slot, or COG_GAMEPAD_COUNT with all four taken, when the pad is
// left out: it stays out until the backend connects it again, as it may once a slot is freed.
uint32_t cog_input_gamepad_connect(const char *name, cog_gamepad_rumble_fn rumble, void *device);
// As cog_input_gamepad_connect, into slot: for tests. False, doing nothing, when slot has a pad already.
bool cog_input_gamepad_connect_slot(uint32_t slot, const char *name, cog_gamepad_rumble_fn rumble, void *device);
// Each false, doing nothing, when slot has no pad.
bool cog_input_gamepad_disconnect(uint32_t slot);
bool cog_input_gamepad_button(uint32_t slot, cog_gamepad_button button, bool down);
bool cog_input_gamepad_axis(uint32_t slot, cog_gamepad_axis axis, float value); // raw: sticks -1..1, triggers 0..1

// Whether slot, button or axis is in its range; if not, fails call.
bool cog_gamepad_slot_ok(const char *call, uint32_t slot);
bool cog_gamepad_button_ok(const char *call, cog_gamepad_button button);
bool cog_gamepad_axis_ok(const char *call, cog_gamepad_axis axis);

#if defined(__linux__)
// ---- Evdev keys (architecture.md, Input): platform/posix/evdev_keys.c's, Linux's and Android's

// The cog_key of the key of evdev code, as linux/input-event-codes.h numbers them: what Wayland's wl_keyboard.key
// carries, an X11 keycode less 8, and an Android key event's scan code. COG_KEY_UNKNOWN for a code cog names no key
// for.
cog_key cog_linux_key_of_evdev_code(uint32_t code);

// The codes cog_linux_key_of_evdev_code reads: every evdev code it names a key for is below this.
constexpr uint32_t cog_linux_evdev_code_count = 128;
#endif

// ---- Gamepad mappings (architecture.md, Input)

// Windows and Linux map a raw device to the standard layout through SDL_GameControllerDB, embedded in their libraries
// alone, its lines read as SDL reads them and applied as GLFW applies them (platform/native/gamepad_mappings.c). A
// device no line maps gets no slot. Every call is pure: none touches the slots.

#if defined(_WIN32)
#define COG_GAMEPAD_PLATFORM "Windows" // the database's platform: field for the built system
#elif defined(__linux__) && !defined(__ANDROID__)
#define COG_GAMEPAD_PLATFORM "Linux"
#endif

#if defined(COG_GAMEPAD_PLATFORM)
// A device's GUID, as SDL builds it.
typedef struct cog_gamepad_guid {
    uint8_t bytes[16];
} cog_gamepad_guid;

// SDL's GUID for a device: the bus, the CRC-16 of name, NULL reading as "", then with a vendor the vendor, product and
// version, each 16 bits little-endian and the first two followed by zeros, else name's first 11 bytes. SDL's driver
// mark and data in bytes 14 and 15 are 0: a backend sets 'x' in byte 14 for an XInput device.
cog_gamepad_guid cog_gamepad_make_guid(uint16_t bus, uint16_t vendor, uint16_t product, uint16_t version,
                                       const char *name);

typedef enum cog_gamepad_input_kind : uint8_t {
    COG_GAMEPAD_INPUT_NONE, // unbound: its button reads up, its axis 0
    COG_GAMEPAD_INPUT_BUTTON,
    COG_GAMEPAD_INPUT_AXIS,
    COG_GAMEPAD_INPUT_HAT,
} cog_gamepad_input_kind;

// The raw input a line binds one output to: `bN`, `aN` or `hN.M`.
typedef struct cog_gamepad_input {
    cog_gamepad_input_kind kind;
    uint8_t index;         // the button's, axis's or hat's
    uint8_t hat_direction; // a hat's bits that press it, SDL's: 1 up, 2 right, 4 down, 8 left
    // The axis's range read, from its rest to its far end: -1 to 1 for the whole axis, 0 to 1 for `+`, 0 to -1 for
    // `-`, each swapped by `~`.
    int8_t from, to;
} cog_gamepad_input;

// A line, parsed: what each output of the standard layout reads.
typedef struct cog_gamepad_mapping {
    cog_gamepad_guid guid; // its CRC bytes 0, as the database writes it; all 0 for the "xinput" line
    bool xinput;           // the line for an XInput device no other line maps, whose GUID field is "xinput"
    uint16_t crc;          // the line's crc: field, the CRC-16 of the names it maps; 0 without one
    cog_gamepad_input buttons[COG_GAMEPAD_BUTTON_COUNT];
    cog_gamepad_input axes[COG_GAMEPAD_AXIS_COUNT];
    // The sticks' halves a `-` or `+` output binds, as in `-leftx:b2`: [axis][0] the negative, [axis][1] the positive.
    cog_gamepad_input stick_halves[COG_GAMEPAD_LEFT_TRIGGER][2];
} cog_gamepad_mapping;

typedef enum cog_gamepad_line_kind : uint8_t {
    COG_GAMEPAD_LINE_MAPPING,   // a mapping for the platform, parsed
    COG_GAMEPAD_LINE_OTHER,     // blank, a comment, another platform's or one its hint: leaves out
    COG_GAMEPAD_LINE_MALFORMED, // the platform's, but not a mapping
} cog_gamepad_line_kind;

// Parses one line of a database, without its line break, for platform, such as COG_GAMEPAD_PLATFORM: mapping is
// filled only for a COG_GAMEPAD_LINE_MAPPING. A hint: on SDL's button labels reads them off, so of two lines that
// differ in it the positional one is taken; any other hint reads its default. `misc1`, the paddles, the touchpad and
// other fields are dropped.
cog_gamepad_line_kind cog_gamepad_parse_line(const char *line, size_t length, const char *platform,
                                             cog_gamepad_mapping *mapping);

// Finds guid's line among text's lines for platform, as SDL does: the line whose crc: field is guid's CRC, else the
// first without one; failing both, the same ignoring the version where guid has a vendor and product; failing that,
// for a GUID with 'x' in byte 14, the "xinput" line. True with mapping filled, false when no line maps guid.
bool cog_gamepad_find_mapping_in(const char *text, size_t size, const char *platform, cog_gamepad_guid guid,
                                 cog_gamepad_mapping *mapping);
// As cog_gamepad_find_mapping_in among the embedded database's lines for COG_GAMEPAD_PLATFORM.
bool cog_gamepad_find_mapping(cog_gamepad_guid guid, cog_gamepad_mapping *mapping);

// The embedded database's text, of size bytes: for tests.
const char *cog_gamepad_database(size_t *size);

// A raw device's state, numbered as SDL numbers its inputs on the system. An input past the counts reads unbound.
typedef struct cog_gamepad_raw_state {
    const float *axes; // -1 to 1 each, in the system's own direction: SDL's, +Y down
    uint32_t axis_count;
    const bool *buttons;
    uint32_t button_count;
    const uint8_t *hats; // SDL's direction bits each
    uint32_t hat_count;
} cog_gamepad_raw_state;

// The standard layout's state: sticks -1 to 1, +Y down, triggers 0 to 1, raw.
typedef struct cog_gamepad_layout_state {
    bool buttons[COG_GAMEPAD_BUTTON_COUNT];
    float axes[COG_GAMEPAD_AXIS_COUNT];
} cog_gamepad_layout_state;

// Applies mapping to raw as GLFW's glfwGetGamepadState does, a trigger's -1 to 1 there reading 0 to 1 here: an axis
// read into an axis keeps its value, scaled from its half where `+` or `-` names one and negated by `~`; into a button
// it presses from its range's middle on; a button or hat reads its range's ends. A stick's halves add to its whole.
// Where GLFW reads a `-` half into an axis from its far end and ignores `~` into a button, they read as SDL reads
// them: from rest, and reversed.
cog_gamepad_layout_state cog_gamepad_apply_mapping(const cog_gamepad_mapping *mapping,
                                                   const cog_gamepad_raw_state *raw);
#endif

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
bool platform_file_path_ok(const char *call, const char *path);

// Why the path, not NULL, may not name a file or a mount, such as "paths may not contain \"..\"", or NULL when it may:
// for a failure found later, which starts with the path or id.
const char *platform_file_path_problem(const char *path);

// A file system of reader's callbacks, as platform_api->fs_create makes, that is a pack file system: packs' own reads
// skip it.
cog_fs cog_fs_create_pack_reader(const cog_fs_reader *reader, void *payload);

// A pack file system's own read of its pack: platform_api->file_read past every pack file system, so packs never wait
// on each other, that calls settled once it is ready, not found or failed. settled runs without the file space's lock,
// on the thread that settled it, which may be inside this call; it may close the file. 0 for a path
// platform_api->file_read refuses.
cog_file cog_file_read_pack(const char *path, void (*settled)(void *payload, cog_file file), void *payload);

// The window (architecture.md, Window). The setters record the changes asked, from any thread, and the window's setters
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
// Without gfx, none opens. open makes the window and gives NULL, or why it could not; then the engine cannot go on, so this fails it with the
// reason (core_api->fail_engine). Once the window is open, calls apply with the changes asked since, if any.
void cog_window_begin_frame(const char *(*open)(const cog_window_changes *), void (*apply)(const cog_window_changes *));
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

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#if defined(__APPLE__)
// Platform info on macOS and iOS, platform/apple/device.c's, from any thread: a sysctl's string into to, "" where it
// cannot be read or does not fit; and what both systems read alike into *info: the vendor, the CPU's name, the logical
// cores, the total RAM and the language.
void cog_apple_read_sysctl(const char *name, char *to, size_t size);
void cog_apple_read_info(cog_system_info *info);

// A key's label as macOS's and iOS's keyboards read it, platform/apple/keys.c's: typed, the UTF-8 a layout types on the
// key with no modifier, into label, upper-cased as on its cap where that keeps its length; "" where typed is empty or
// its label does not fit.
void cog_apple_label_key(const char *typed, cog_key_label label);

// Gamepads on macOS and iOS, platform/apple/gamepads.m's: the GameController framework's controllers with an extended
// gamepad profile, handed to the Input section's backend interface. Their changes come on the main queue, which the
// main thread's run loop serves, as AppKit's and UIKit's events do. All are the main thread's; a controller is a
// GCController *, as a void * for C.

// Connects the controllers present, and those the framework tells of from then on, as cog_run starts. Stop leaves
// them, freeing their slots, as it ends; on iOS, whose cog_run never returns, they are followed for the app's life. iOS
// tells of none that comes or goes while the app is in the background, so from start on, as the scene comes back, the
// controllers the framework no longer lists are disconnected and those it lists connected.
void cog_apple_gamepads_start(void);
void cog_apple_gamepads_stop(void);

// The connect path: the controller takes the lowest free slot, which it gives, unless it has no extended gamepad
// profile, is connected already or finds all four slots taken: COG_GAMEPAD_COUNT then.
uint32_t cog_apple_gamepad_connect(void *controller);
// The disconnect path: the controller's slot freed, if it has one, and once started, taken by a controller present and
// left out, if any.
void cog_apple_gamepad_disconnect(void *controller);

// For tests.
void *cog_apple_make_gamepad(void);           // +[GCController controllerWithExtendedGamepad], until freed
void cog_apple_free_gamepad(void *controller);
// Sets the extended gamepad profile's element named as its property, such as "buttonA" or "leftThumbstick": a
// button's value to x, a direction pad's to x and y, +y up as the framework has it. Then serves the main queue until
// the change's handlers have run.
void cog_apple_set_gamepad_element(void *controller, const char *element, float x, float y);
// The first of the framework's controllers present with an extended gamepad profile, NULL for none, after serving
// the main run loop once without waiting; and a controller's vendorName, "" for none, cut to fit size.
void *cog_apple_present_gamepad(void);
void cog_apple_gamepad_vendor(void *controller, char *vendor, size_t size);
#if TARGET_OS_IOS
// Posts UISceneWillEnterForegroundNotification, as UIKit does as the scene comes back from the background, then serves
// the main queue until its observers have run.
void cog_apple_post_scene_return(void);
#endif
#endif

#if defined(__linux__) && !defined(__ANDROID__)
// Gamepads on Linux, platform/linux/gamepads.c's: evdev's event nodes with keys and absolute axes, mapped through the
// Gamepad mappings section and handed to the Input section's backend interface, without udev. Plugging is heard
// through inotify on the folder of the nodes: creation, attribute changes and deletion; a node that cannot be opened
// when it appears, as before udev grants access to it, is tried again at its next attribute change. A read failing
// with ENODEV disconnects that pad alone. All are the main thread's.

// Watches folder's event nodes, /dev/input for cog_run and a folder of the test's own for tests, connecting those
// present, as cog_run starts. Stop disconnects every pad, freeing their slots, as it ends.
void cog_linux_gamepads_start(const char *folder);
void cog_linux_gamepads_stop(void);
// Each frame: the nodes plugged and unplugged since, then each pad's events, read without waiting.
void cog_linux_gamepads_read(void);

constexpr uint32_t cog_linux_key_count = 0x300;  // evdev's KEY_CNT
constexpr uint32_t cog_linux_axis_count = 0x40;  // evdev's ABS_CNT

// An evdev device as its node's ioctls describe it, or as a test stands one in.
typedef struct cog_linux_evdev_device {
    char name[256];                                 // EVIOCGNAME's
    uint16_t bus, vendor, product, version;         // EVIOCGID's
    uint8_t keys[cog_linux_key_count / 8];          // EVIOCGBIT(EV_KEY)'s bits: the key codes it has
    uint8_t keys_down[cog_linux_key_count / 8];     // EVIOCGKEY's bits: those down
    uint8_t axes[cog_linux_axis_count / 8];         // EVIOCGBIT(EV_ABS)'s bits: the absolute axes it has
    struct {
        int32_t value, minimum, maximum;
    } ranges[cog_linux_axis_count];                 // EVIOCGABS's, by axis code
} cog_linux_evdev_device;

// Connects device into the lowest free slot, as its node's: buttons numbered as SDL numbers them by key code, absolute
// axes in code order with ABS_HAT0X to ABS_HAT3Y as hats, each axis scaled from its range to -1 to 1, and its state as
// it is now handed to the slot. node is its node, open, -1 for a stand-in, which the pad owns once connected; it
// rumbles where it was opened read-write and has FF_RUMBLE. The slot, or COG_GAMEPAD_COUNT, taking nothing and leaving
// node to the caller, when the device lacks keys or absolute axes, no line maps its GUID or all four slots are taken.
uint32_t cog_linux_gamepad_connect(const cog_linux_evdev_device *device, int node);
// An event of slot's pad, as an input_event's type, code and value: a report hands the slot the changes before it.
void cog_linux_gamepad_event(uint32_t slot, uint16_t type, uint16_t code, int32_t value);
// Frees slot's pad, closing its node.
void cog_linux_gamepad_disconnect(uint32_t slot);

// Keep-awake on Linux, platform/linux/device.c's, for tests: where the session's screensaver was asked to stay off,
// waits for a ping's answer from it, so that its answer to Inhibit has been received, for the inhibition's release
// to read. The main thread's.
void cog_linux_screensaver_sync(void);
#endif

#if TARGET_OS_OSX
// macOS's window, from AppKit's code in platform/macos/. All are the main thread's.

void *cog_macos_metal_layer(void); // the CAMetalLayer the window's view hosts, for gfx's surface; NULL before it opens

// For tests.
bool cog_macos_has_application(void);      // whether NSApplication has been made
uint32_t cog_macos_window_count(void);     // the windows cog has open
void cog_macos_close_window(void);         // a close request, as from the close button: performClose:
void cog_macos_terminate(void);            // as ⌘Q: [NSApp terminate:]
void cog_macos_resize_window(cog_size size); // the content, in pixels, as the user resizes it: its event comes at once
// As the minimise button and the Dock's restore: the event comes once AppKit's animation ends, as an AppKit event.
void cog_macos_minimize_window(bool minimized);

// What the NSWindow shows, as AppKit reads it.
typedef struct cog_macos_window_info {
    char title[64];                 // cut to fit
    double scale;                   // the backing scale: pixels per point
    double width, height;           // the content's size, in points
    double min_width, min_height;   // contentMinSize, in points
    bool resizable;                 // whether the style has NSWindowStyleMaskResizable
    bool fullscreen;                // whether the style has NSWindowStyleMaskFullScreen
    bool above_normal;              // whether its level is above NSNormalWindowLevel, other applications' windows'
    bool on_every_space;            // whether it joins every Space, full-screen applications' too
    uint32_t screen;                // the index in NSScreen.screens of the screen it is on; UINT32_MAX for none
} cog_macos_window_info;

void cog_macos_read_window(cog_macos_window_info *info);

// A screen as AppKit gives it.
typedef struct cog_macos_screen_info {
    uint32_t display;     // its CGDirectDisplayID, NSScreenNumber
    double width, height; // its frame's size, in points
    double scale;         // its backing scale: pixels per point
    double refresh_rate;  // maximumFramesPerSecond, in Hz
} cog_macos_screen_info;

uint32_t cog_macos_screen_count(void);                                  // NSScreen.screens'
void cog_macos_read_screen(uint32_t index, cog_macos_screen_info *info); // NSScreen.screens[index]; 0: the main one
void cog_macos_move_window_to_screen(uint32_t index); // the window centred on NSScreen.screens[index]'s visible frame
uint32_t cog_macos_display_link_display(void);         // the display the display link follows; 0 without one

// The cursor over the window, as cog shows it.
typedef struct cog_macos_cursor_info {
    cog_cursor shape; // the shape shown, or kept while hidden
    bool visible;     // whether the cursor rect shows the shape rather than an invisible cursor
    bool arrow;       // whether the shape's cursor is the arrow, as one whose cursor files are missing falls back to
    bool locked;      // whether the lock is held: the cursor detached from the mouse
    double x, y;      // NSEvent's mouseLocation from the content's centre, in points
} cog_macos_cursor_info;

void cog_macos_read_cursor(cog_macos_cursor_info *info);

// The mouse's events, as AppKit makes them, posted to the application's own queue for the next step to read, each in
// the window at x and y, its locationInWindow: points up from the window's bottom left. They wait, the run loop run,
// until AppKit would place them there, which it does once the window server has told it where the window is.
void cog_macos_post_mouse_button(int32_t number, bool down, double x, double y); // buttonNumber: 0 left, 1 right, 2...
// A move by dx and dy, its deltaX and deltaY, +Y down: a drag of the button numbered dragging, or none where it is -1.
void cog_macos_post_mouse_move(double x, double y, int32_t dx, int32_t dy, int32_t dragging);
// A scroll of dx and dy, its scrollingDeltaX and scrollingDeltaY: lines, or a precise device's points where precise;
// inverted as natural scrolling marks it, isDirectionInvertedFromDevice.
void cog_macos_post_scroll(double x, double y, int32_t dx, int32_t dy, bool precise, bool inverted);

// Whether IOKit's list of this process's power assertions holds PreventUserIdleDisplaySleep, keep-awake's. From any
// thread.
bool cog_macos_display_kept_awake(void);

// The keyboard. A key code is HIToolbox's kVK_ code, and flags are NSEventModifierFlags, the device-dependent ones
// included: IOKit's NX_*MASK.

// The cog_key of the key of code, as an ISO keyboard where iso, or not; COG_KEY_UNKNOWN for a code with none.
cog_key cog_macos_key_of_code(uint16_t code, bool iso);
bool cog_macos_iso_keyboard(void); // whether the keyboard typed on last is ISO, as LMGetKbdType tells
// Whether flagsChanged's flags hold key, a modifier key but Caps Lock; false for another key.
bool cog_macos_modifier_down(cog_key key, uint64_t flags);

// The NSEventTypes of the keyboard.
typedef enum cog_macos_key_event {
    COG_MACOS_KEY_DOWN = 10,
    COG_MACOS_KEY_UP = 11,
    COG_MACOS_FLAGS_CHANGED = 12,
} cog_macos_key_event;

// Posts to the application's own queue, read at the next step, the event of the key of code with flags, repeating
// where repeat, typing typed, UTF-8, or nothing where NULL; a change of the modifiers types nothing.
void cog_macos_post_key(cog_macos_key_event type, uint16_t code, uint64_t flags, bool repeat, const char *typed);
// The same event, with no flags and no repeat, made and read at once as the pump reads one, never posted, so it reaches
// no other application nor the window server.
void cog_macos_read_made_key(cog_macos_key_event type, uint16_t code, const char *typed);

// The layout changes this process was told of, each counted once its labels were read.
uint64_t cog_macos_layout_changes(void);

bool cog_macos_application_hidden(void); // as ⌘H hides it
void cog_macos_unhide(void);

// Text input. The content view's NSTextInputClient calls, made as the text input system makes them, with UTF-8 for
// their NSStrings.
bool cog_macos_text_view_responds(void);                       // whether the content view is the first responder
void cog_macos_insert_text(const char *utf8, bool attributed); // insertText:, an NSAttributedString where attributed
// insertText: replacing the range of location and length UTF-16 units, NSNotFound's location for none.
void cog_macos_replace_text(const char *utf8, bool attributed, uint64_t location, uint64_t length);
// setMarkedText:, its selected range location and length UTF-16 units.
void cog_macos_mark_text(const char *utf8, uint64_t location, uint64_t length);
void cog_macos_unmark_text(void);                              // unmarkText
bool cog_macos_has_marked_text(void);                          // hasMarkedText
uint32_t cog_macos_marked_text_discards(void); // the discardMarkedText calls turning text input off made
// firstRectForCharacterRange:'s rectangle, and the window's content's, on the screen in points: x, y, width, height.
void cog_macos_first_rect(double out[4]);
void cog_macos_content_on_screen(double out[4]);
#endif

#if TARGET_OS_IOS
// ---- iOS's log (api.md, Logging): platform/ios/log.c's
// Writes core_api->log's line, "LEVEL: message", to the unified log under the subsystem com.dvoyni.cog, at level's type:
// core_api->log's default output, beside stderr.
void cog_ios_log_write(cog_log_level level, const char *line);

// ---- iOS's touches (architecture.md, Input): platform/ios/touches.c's
//
// The CAMetalLayer view's touchesBegan, touchesMoved, touchesEnded and touchesCancelled hand each UITouch here, by the
// method it came to, the UITouch's address, which names it for as long as it is down, and its location in the view's
// points. The shared input gives it a touch id of cog's own at its beginning, so an address UIKit gives again later is
// another touch. All are the main thread's.

typedef enum cog_ios_touch_phase {
    COG_IOS_TOUCH_BEGAN,
    COG_IOS_TOUCH_MOVED,
    COG_IOS_TOUCH_ENDED,
    COG_IOS_TOUCH_CANCELLED, // as when a system gesture takes the touch
} cog_ios_touch_phase;

// Reads a touch of phase, at points in the view, which scale, the view's points to pixels, turns into window pixels:
// one beginning goes down there, one moving moves there, and one ending or cancelled moves there and lifts.
void cog_ios_read_touch(cog_ios_touch_phase phase, uint64_t id, cog_vec2 points, float scale);

// ---- iOS's window (architecture.md, Window): platform/ios/window.m's

// The safe area of a window size pixels across, at scale pixels per point, that the view's safe-area insets, in
// points, leave: each inset turned to whole pixels, so the island or the notch, the rounded corners and the home
// indicator lie outside it.
cog_rect cog_ios_safe_area(cog_size size, float scale, cog_insets insets);

// The orientations the view controller tells UIKit it supports, as a UIInterfaceOrientationMask, for orientation
// within bundle, those the bundle's Info.plist lists: both landscape sides for landscape, portrait for portrait, and
// for any the bundle's own. Where orientation shares none with bundle, on which UIKit would throw, the bundle's, with
// an error naming both.
uint32_t cog_ios_supported_orientations(cog_orientation orientation, uint32_t bundle);

// ---- iOS's keys and typed text (architecture.md, Input): platform/ios/keys.c's
//
// The window's view, or the hidden text field while text input is on, hands each UIPress with a UIKey here as
// pressesBegan, pressesEnded and pressesCancelled give it, before UIKit's text system sees it; and the field hands the
// edits the on-screen keyboard and the text system make. All are the main thread's.

// The cog_key of a HID usage of the keyboard page, as a UIKey's keyCode gives it: by its place, as SDL's scancodes,
// which are those usages, place it. COG_KEY_UNKNOWN for a usage cog names no key for.
cog_key cog_ios_key_of_usage(uint32_t usage);

// The usages cog_ios_key_of_usage reads, through Right GUI: every usage it names a key for is below this.
constexpr uint32_t cog_ios_usage_count = 0xE8;

// Reads the key of usage going down, or up, as pressesEnded and pressesCancelled have it; a usage with no key does
// nothing. unmodified is what UIKit says the key types with no modifier, its charactersIgnoringModifiers as UTF-8,
// given as it goes down with no modifier held but Caps Lock, NULL otherwise: the key's label from the next update, in
// the form cog_apple_label_key gives.
void cog_ios_read_press(uint32_t usage, bool down, const char *unmodified);

// Text inserted, UTF-8: typed, but for its newlines, which read as Enter pressed and released, unless Return or the
// keypad's Enter is down, the key that typed it. The field's Return, which inserts nothing, comes as "\n".
void cog_ios_insert_text(const char *utf8);

// The field's deleteBackward with nothing in it to delete: Backspace pressed and released, unless Backspace is down,
// the key that deleted.
void cog_ios_delete_backward(void);

// A change of the field's text, text, UTF-8, and its marked text, marked, NULL or "" for none, with the selected range
// in UTF-16 units from marked's start. With marked text, that is the composition, its range at the start of the
// characters the units end inside, and text is not read. Without, the composition ends, and text is diffed against what
// C was last told: the code points after their common start deleted, each a Backspace pressed and released unless
// Backspace is down, then the rest inserted, as cog_ios_insert_text inserts it.
void cog_ios_field_edited(const char *text, const char *marked, uint32_t selection_start, uint32_t selection_end);

// The field emptied as text input turns on: C was last told "".
void cog_ios_field_emptied(void);

// The field's traits for text input's kind: its UIKeyboardType's value and whether its entry is secure.
typedef struct cog_ios_text_traits {
    uint32_t keyboard_type;
    bool secure;
} cog_ios_text_traits;
cog_ios_text_traits cog_ios_text_traits_of(cog_text_input kind);
#endif

#if defined(__wasm__)
// The web's window, the page's canvas, from platform/web/window.c: cog_run's step 1, and a windowed test's. Opens the
// canvas once asked, applies the changes asked since, and reports its state as measured now.
void cog_web_window_begin_frame(void);

// The web's keyboard, from platform/web/keyboard.c and its keyboard.js, on the main thread: from the start of cog_run
// and of a windowed test, the page's keys and the layout map's labels; and text input, on or off as the window applies
// its change: on focuses the hidden input element whose text is typed and whose composition is read, its inputmode and
// type the kind's, off commits its composition and gives focus back to the canvas; and the candidate area, in window
// pixels, where the hidden input stands.
void cog_web_watch_keyboard(void);
[[clang::import_module("cog"), clang::import_name("set_text_input")]] void cog_web_set_text_input(cog_text_input kind);
[[clang::import_module("cog"), clang::import_name("place_text_input")]] void
cog_web_place_text_input(float x, float y, float w, float h, float caret_x);

// The web's mouse, wheel and touch, from platform/web/pointer.c: as the window opens, has cog.js hand the canvas's
// pointer and wheel events to the snapshot from then on.
void cog_web_watch_pointer(void);

// Gamepads on the web, from platform/web/gamepads.c: the Gamepad API's pads, handed to the Input section's backend
// interface. Start watches the page's gamepadconnected and gamepaddisconnected events and connects the pads the page
// shows already: cog_run's, as it starts, and a test's own, since a test reads no real pad unless it starts them.
// Stop disconnects the pads and stops watching. All are the main thread's.
void cog_web_gamepads_start(void);
void cog_web_gamepads_stop(void);

// Each frame's, at step 1, doing nothing unless started: connects and disconnects the pads as the events heard since
// tell, connects those left out while a slot is free, and reads every connected pad from navigator.getGamepads().
void cog_web_read_gamepads(void);

// From platform/web/run.c, for the writes the browser completes once the game gives control back: in a test's step,
// waits for the browser's next animation frame through JSPI and returns true; elsewhere, in cog_run's frames or the
// step a visibility change runs, returns false at once, since nothing can wait there.
bool cog_web_wait_for_frame_in_test(void);

// cog.js's, set by platform/web/run.c: whether a background job's item may suspend the game through JSPI until the
// browser answers what it asked for. In cog_test_run's body and its steps it may, so that what a step asks is answered
// in it, as natively, but not in the step a visibility change runs, nor under cog_run, which nothing can suspend.
[[clang::import_module("cog"), clang::import_name("may_items_wait")]] bool cog_web_may_items_wait(void);

// From platform/web/disk.c: the disks' operations handed to the browser and not yet answered, and the read-write
// disk's writes and removes among them.
uint32_t cog_web_disk_operations_in_browser(void);
uint32_t cog_web_disk_writes_in_browser(void);
#endif

#if defined(_WIN32)
// Windows' device calls, from platform/windows/device.c: what a test may put in place of the system's own.

// What cog_system_open_url launches a URL with, UTF-16, on the main thread with COM initialised: ShellExecuteW's
// open unless a test puts its own in place. Whether it launched.
extern bool (*cog_windows_launch_url)(const wchar_t *url);

// The HANDLE cog_system_poll_low_memory reads, memory being low while it is signalled: a LowMemoryResourceNotification
// made at the first poll, unless a test puts its own event in place before.
extern void *cog_windows_low_memory_notification;

// Windows' window, from platform/windows/. All are the main thread's.

// For tests: the window's HWND, NULL before it opens and once it closes; and while set, the window class is registered
// with a wrong structure size, which Windows refuses, so the window cannot be made.
void *cog_windows_window(void);
extern bool cog_windows_class_refused;

// Gamepads on Windows, from platform/windows/gamepads.c: XInput's four pads, handed to the Input section's backend
// interface, beside DirectInput's below. XInput's layout is the standard one, so they map directly. All are the main
// thread's.

// A pad's state as XInput gives it, XINPUT_GAMEPAD's fields.
typedef struct cog_xinput_gamepad {
    uint16_t buttons;                    // XINPUT_GAMEPAD_* bits, the Guide's 0x0400 among them
    uint8_t left_trigger, right_trigger; // 0 to 255
    int16_t left_thumb_x, left_thumb_y, right_thumb_x, right_thumb_y; // -32768 to 32767, +Y up
} cog_xinput_gamepad;

// XInput's calls, which a test may put in place of xinput1_4.dll's own before cog_windows_gamepads_start.
typedef struct cog_xinput_calls {
    // XInputGetStateEx's, ordinal 100, which gives the Guide: whether a pad is at index, its state in gamepad.
    bool (*get_state)(uint32_t index, cog_xinput_gamepad *gamepad);
    // XInputGetCapabilities': whether a pad is at index, its XINPUT_DEVSUBTYPE_* and XINPUT_CAPS_* flags.
    bool (*get_capabilities)(uint32_t index, uint8_t *subtype, uint16_t *flags);
    // XInputSetState's: the left motor's speed and the right's, 0 to 65535.
    void (*set_state)(uint32_t index, uint16_t left_motor, uint16_t right_motor);
} cog_xinput_calls;

// xinput1_4.dll's calls, loaded at cog_windows_gamepads_start, unless a test put its own in place; with no DLL, none
// finds a pad.
extern cog_xinput_calls cog_windows_xinput;

// Opens the gamepads' hidden top-level window, which hears devices plugged in and out as WM_DEVICECHANGE, so pads work
// without a game window, and connects the pads present: cog_run's, as it starts. Stop disconnects them, their motors
// stopped, and closes the window.
void cog_windows_gamepads_start(void);
void cog_windows_gamepads_stop(void);

// Each frame's, at step 1, once started: takes the hidden window's messages; after a device change, looks for pads at
// the empty XInput indices, since polling one is slow, and for DirectInput's devices; reads every connected pad,
// disconnecting those gone, and connects those left out while a slot is free; and stops a rumble whose duration has
// passed in the engine's time.
void cog_windows_read_gamepads(void);

// For tests: the hidden window's HWND, NULL until started and once stopped.
void *cog_windows_gamepad_window(void);

// The system's cursor calls, unless a test puts its own in place, so that it holds a lock and hides the cursor without
// touching the user's: ClipCursor, given a RECT *, or NULL to let cog's clip go, and SetCursor, given an HCURSOR, or
// NULL for none.
extern void (*cog_windows_clip_cursor)(const void *rect);
extern void (*cog_windows_set_cursor)(void *cursor);

// The cursor over the window, as cog shows it.
typedef struct cog_windows_cursor_info {
    cog_cursor shape; // the shape shown, or kept while hidden
    void *shown;      // the HCURSOR set over the client area: NULL while hidden or locked
    bool locked;      // whether the lock is held: the cursor clipped to the client area's centre
} cog_windows_cursor_info;

void cog_windows_read_cursor(cog_windows_cursor_info *info);

// Windows' keyboard, from platform/windows/keys.c. All are the main thread's.

// The cog_key of the key a key message's scancode names, lParam's bits 16 to 23, extended where its bit 24 is set: by
// its place, as SDL's table places it; COG_KEY_UNKNOWN for a scancode it places nowhere.
cog_key cog_windows_key_of_scancode(uint32_t scancode, bool extended);

// A key message as the window procedure is given it, with the time GetMessageTime gives it.
typedef struct cog_windows_key_message {
    uint32_t message; // WM_KEYDOWN, WM_KEYUP, WM_SYSKEYDOWN or WM_SYSKEYUP
    uintptr_t wparam; // its virtual key
    intptr_t lparam;  // its repeat count, scancode and flags
    int32_t time;
} cog_windows_key_message;

// Reads key into the input, as the window procedure does, with SDL's corrections; next is the message after it in the
// thread's queue, or NULL. A left Ctrl going down with a right Alt going down next at the same time is AltGr's, dropped
// with its repeats and its release; VK_PACKET, a character SendInput sends as Unicode, and VK_PROCESSKEY, a key an
// IME takes, are no key. A down of a key read
// down already is its repeat, whatever its previous state, and downs combined into one message, counted in its repeat
// count, are a press, unless the key is down already, and its repeats.
void cog_windows_read_key(const cog_windows_key_message *key, const cog_windows_key_message *next);

// What layout, an HKL, types on each key, as cog_input_labels takes them, into the labels of the keys it labels.
void cog_windows_read_layout_labels(void *layout, cog_key_label *labels);

// IMM32's calls on the window's input context, from platform/windows/text.c, which a test may replace, each given the
// window's HWND; with no context, the system's read nothing and do nothing.
typedef struct cog_imm_calls {
    // ImmGetCompositionStringW's: what index, a GCS_ value, names of the composition, copied into buffer, size bytes,
    // and the bytes it takes, or with size 0 the bytes it would take; GCS_CURSORPOS's caret as the value itself.
    // Negative where it cannot be read.
    int32_t (*read)(void *hwnd, uint32_t index, void *buffer, uint32_t size);
    // ImmNotifyIME's NI_COMPOSITIONSTR with CPS_COMPLETE: the IME commits its composition, as WM_IME_COMPOSITION.
    void (*complete)(void *hwnd);
    // ImmSetCandidateWindow's, form a CANDIDATEFORM *: where the IME's candidates go.
    void (*place_candidates)(void *hwnd, const void *form);
} cog_imm_calls;

extern cog_imm_calls cog_windows_imm;

// DirectInput's pads, from platform/windows/dinput.c: those XInput does not take, through DirectInput 8 from
// dinput8.dll loaded at run time, mapped through SDL_GameControllerDB (the Gamepad mappings section), their code
// following GLFW's. They are looked for as the gamepads start and after each device change the hidden window hears,
// which is also their cooperative level's window, read with XInput's pads each frame, and have no rumble.

// A game controller DirectInput enumerates, from its DIDEVICEINSTANCEW.
typedef struct cog_dinput_device {
    uint8_t instance[16];     // guidInstance's bytes, which tell the device apart while it is attached
    uint16_t vendor, product; // from guidProduct's Data1 where its Data4 ends in "PIDVID", else 0
    char name[780];           // tszProductName's 260 UTF-16 units in UTF-8
} cog_dinput_device;

// An object of a device, as its EnumObjects gives it: one of DIJOYSTATE's six axes, a slider, a button or a POV hat.
typedef enum cog_dinput_object : uint8_t {
    COG_DINPUT_X_AXIS,
    COG_DINPUT_Y_AXIS,
    COG_DINPUT_Z_AXIS,
    COG_DINPUT_RX_AXIS,
    COG_DINPUT_RY_AXIS,
    COG_DINPUT_RZ_AXIS,
    COG_DINPUT_SLIDER,
    COG_DINPUT_BUTTON,
    COG_DINPUT_POV,
} cog_dinput_object;

constexpr uint32_t cog_dinput_object_capacity = 128; // the objects of a device kept, in their order

// A device's state, DIJOYSTATE's fields, as GetDeviceState fills them.
typedef struct cog_dinput_state {
    int32_t axes[8];     // lX, lY, lZ, lRx, lRy, lRz and the two sliders, each -32768 to 32767, +Y down
    uint32_t povs[4];    // hundredths of a degree clockwise from up, 0xFFFF in the low word while centred
    uint8_t buttons[32]; // 0x80 set while down
} cog_dinput_state;

typedef enum cog_dinput_read_result : uint8_t {
    COG_DINPUT_READ,   // the state was read
    COG_DINPUT_LOST,   // DIERR_INPUTLOST or DIERR_NOTACQUIRED: the device is to be acquired again
    COG_DINPUT_FAILED, // any other failure
} cog_dinput_read_result;

// DirectInput's and raw input's calls, which a test may put in place of the system's own before
// cog_windows_gamepads_start.
typedef struct cog_dinput_calls {
    // EnumDevices' game controllers attached: found with each one, and payload.
    void (*enumerate)(void (*found)(const cog_dinput_device *device, void *payload), void *payload);
    // GetRawInputDeviceList's HID devices: found with each one's vendor, product and RIDI_DEVICENAME, and payload.
    void (*list_raw_inputs)(void (*found)(uint16_t vendor, uint16_t product, const char *name, void *payload),
                            void *payload);
    // CreateDevice for the device instance names, its cooperative level the hidden window's, non-exclusive and in the
    // background, DIJOYSTATE's data format, and every axis's range -32768 to 32767, then Acquire: the device, or NULL
    // where it could not be made, its objects in objects, up to cog_dinput_object_capacity, and their count.
    void *(*open)(const uint8_t instance[16], cog_dinput_object *objects, uint32_t *object_count);
    cog_dinput_read_result (*read)(void *device, cog_dinput_state *state); // Poll, then GetDeviceState
    void (*acquire)(void *device);                                         // Acquire
    void (*close)(void *device);                                           // Unacquire, then Release
} cog_dinput_calls;

// DirectInput's calls, through dinput8.dll loaded at cog_windows_gamepads_start, unless a test put its own in place;
// with no DLL, none finds a device.
extern cog_dinput_calls cog_windows_dinput;

// A WM_INPUT message's mouse motion, RAWMOUSE's fields.
typedef struct cog_windows_raw_mouse {
    uint16_t flags; // usFlags: MOUSE_MOVE_RELATIVE, or MOUSE_MOVE_ABSOLUTE, with MOUSE_VIRTUAL_DESKTOP where it spans
                    // the whole desktop rather than the primary monitor
    int32_t x, y;   // lLastX and lLastY: the motion in the device's counts, or the position from 0 to 65535
} cog_windows_raw_mouse;

// What reads a WM_INPUT message's raw input, given its HRAWINPUT, into mouse: GetRawInputData's, unless a test puts its
// own in place. Whether it was a mouse's.
extern bool (*cog_windows_read_raw_mouse)(void *raw_input, cog_windows_raw_mouse *mouse);
#endif

// ---- Packs (architecture.md, Files: Pack files)

// The pack format's reader, for memory packs and pack file systems, and for cogtool's writer to be checked against.
// Every number is 32-bit unsigned, little-endian: the file count; per file its path's length, the UTF-8 path with no
// terminator, its data's offset from the pack's start and its size; then the data.

// One file of a pack: pointers into the pack's bytes.
typedef struct cog_pack_file {
    const char *path; // path_length bytes, not terminated
    uint32_t path_length;
    cog_bytes data;
} cog_pack_file;

// A pack's table of contents, sorted by path bytes.
typedef struct cog_pack_toc {
    cog_pack_file *files; // from core_api->alloc; core_api->free frees it
    uint32_t count;
} cog_pack_toc;

// The longest reason cog_pack_read gives, terminator included.
constexpr size_t cog_pack_reason_size = 160;

// Reads pack's table of contents into *toc. False when the pack is malformed, with *toc empty and the reason in reason:
// truncated; an offset or size past its end; a path empty, starting or ending with "/", with an empty component, "..",
// or a NUL byte; a path twice; or a path that is a file and a directory both.
bool cog_pack_read(cog_bytes pack, cog_pack_toc *toc, char reason[cog_pack_reason_size]);

// ---- Disks (architecture.md, Files: Disk roots)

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
cog_fs_result cog_disk_read_file(const char *full, void **bytes, size_t *size, char reason[cog_disk_reason_size]);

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

// Apple's: the folder an executable at path ships its files in, from core_api->alloc. A macOS bundle's Contents/Resources
// when path lies in its Contents/MacOS, else path's folder, as an iOS bundle has it.
char *cog_disk_files_folder_of(const char *executable);

#if defined(__ANDROID__)
// ---- Android's log and entry point (api.md, Logging; architecture.md, Platform code and Entry points)

// The most bytes cog writes in one logcat entry, which drops what goes past about 4 KB.
constexpr size_t cog_android_log_piece_limit = 4000;

// How many of length bytes of UTF-8 text the first logcat entry takes: all of them up to the limit, else the most up
// to it that end where a character ends. Bytes that are no UTF-8 are cut at the limit.
size_t cog_android_log_piece_length(const char *text, size_t length);

// Writes length bytes of UTF-8 text to logcat under cog's tag, at level's priority, in the pieces
// cog_android_log_piece_length cuts: core_api->log's default output in an app, platform/android/log.c's.
void cog_android_log_write(cog_log_level level, const char *text, size_t length);

// Whether this process is an app, whose main() ANativeActivity_onCreate started, rather than a plain executable, as
// one run through adb shell is: platform/android/run.c's.
bool cog_android_is_app(void);

// ---- CogActivity (architecture.md, Platform code): platform/android/activity.c's

#include <android/native_activity.h>
#include <jni.h>

// Called by each ANativeActivity_onCreate, on the UI thread: makes activity the one alive. The first in the process
// binds CogActivity, registering its natives, or logs once that the activity is none.
void cog_android_activity_created(ANativeActivity *activity);

// Called by each activity's onDestroy, on the UI thread: lets activity go, if it is the one alive, and gives whether
// it was the one alive and is finishing, as at a finish or a task removed, rather than being made again or finished
// once Android has made the next one, as a launch that clears the task does.
bool cog_android_activity_destroyed(ANativeActivity *activity);

// Finishes the activity alive, from any thread, and gives whether there was one: its finish() runs on the UI thread.
bool cog_android_finish_activity(void);

// How often CogActivity was bound and its natives registered: 1 once an app whose activity is a CogActivity has
// started, else 0, whatever activities Android makes again.
uint32_t cog_android_natives_registration_count(void);

// A call into the activity alive: env is the calling thread's, and activity a reference to its Java object, which
// lasts the call.
typedef void (*cog_android_activity_fn)(JNIEnv *env, jobject activity, void *payload);

// Calls fn with the activity alive and payload, from any thread, and gives whether it did: not where the activity is
// no CogActivity, outside an app, or between an onDestroy and the next onCreate. The activity stays alive through the
// call, since its onDestroy waits for it, so fn must not wait for the UI thread, such as on what it posts there, and
// must not call this again. An exception fn leaves is logged and cleared.
bool cog_android_call_activity(cog_android_activity_fn fn, void *payload);

// The UI thread's: the activity alive, CogActivity or not; NULL between an onDestroy and the next onCreate.
ANativeActivity *cog_android_activity_alive(void);

// ---- Android's lifecycle (architecture.md, Window events and lifecycle): platform/android/run.c's

// NativeActivity's onLowMemory, from any thread, activity unused: the next frame's step 1 hands the warning to
// cog_loop_low_memory, and cog's thread is woken for it.
void cog_android_record_low_memory(ANativeActivity *activity);

// A call into the activity alive's native side, such as ANativeActivity_setWindowFlags.
typedef void (*cog_android_native_activity_fn)(ANativeActivity *activity, void *payload);

// Calls fn with the activity alive and payload, from any thread, under the lock cog_android_call_activity takes, and
// gives whether it did: whatever the activity's class, but not outside an app or between an onDestroy and the next
// onCreate. fn must not wait for the UI thread, nor call either again.
bool cog_android_call_native_activity(cog_android_native_activity_fn fn, void *payload);

// ---- Android's device calls (architecture.md, Platform info and device): platform/android/device.c's

// Called by each ANativeActivity_onCreate, on the UI thread with the activity's lock held: keep-awake set on activity
// as the game wants it.
void cog_android_device_take_activity(ANativeActivity *activity);

// The one place each device call reaches Android, on cog's main thread inside cog_android_call_activity: the real
// calls unless a test puts stand-ins in place. cog_android_start_activity calls the activity's startActivity(intent),
// and cog_android_vibrate the vibrator's vibrate(VibrationEffect.createOneShot(milliseconds, amplitude)), amplitude
// from 1 to 255 or -1, Vibrator.DEFAULT_AMPLITUDE. Either may leave a Java exception pending, which the caller logs.
extern void (*cog_android_start_activity)(JNIEnv *env, jobject activity, jobject intent);
extern void (*cog_android_vibrate)(JNIEnv *env, jobject vibrator, jlong milliseconds, jint amplitude);

// ---- Android's window settings and display (architecture.md, Window): platform/android/window.c's

// ActivityInfo's SCREEN_ORIENTATION_ value that orientation asks setRequestedOrientation for, each within the
// player's rotation lock: full user for any, user landscape or user portrait.
int32_t cog_android_screen_orientation(cog_orientation orientation);

// The calls fullscreen makes to hide and show the status and navigation bars.
typedef enum cog_android_fullscreen_calls {
    // The decor view's setSystemUiVisibility with cog_android_system_ui_flags, set again as the window regains focus,
    // since Android clears them: API 29's.
    COG_ANDROID_FULLSCREEN_IMMERSIVE_FLAGS,
    // The window's WindowInsetsController hiding the bars, shown for a moment by a swipe, and showing them: from
    // API 30.
    COG_ANDROID_FULLSCREEN_INSETS_CONTROLLER,
} cog_android_fullscreen_calls;

// The calls fullscreen makes at api_level.
cog_android_fullscreen_calls cog_android_fullscreen_calls_at(int api_level);

// View's SYSTEM_UI_FLAG_ values API 29 sets for fullscreen, immersive sticky, or for none, 0.
int32_t cog_android_system_ui_flags(bool fullscreen);

// Called by each ANativeActivity_onCreate, on the UI thread, after cog_android_activity_created: the first adds the
// pipe of the requests to the UI thread's looper. Each reads the display and the density, and makes the requests asked
// so far again, on an activity Android makes again.
void cog_android_window_created(ANativeActivity *activity);

// The UI thread's, from run.c's onConfigurationChanged: reads the display and the density again.
void cog_android_window_configuration_changed(ANativeActivity *activity);

// The UI thread's, from run.c's onWindowFocusChanged: at API 29, sets the immersive flags again as the window regains
// focus, since Android clears them.
void cog_android_window_focus_changed(ANativeActivity *activity, bool focused);

// cog's thread's: asks the UI thread for the orientation and fullscreen among changes, the last of each winning, made
// through the pipe on the activity alive and again on each one after it. Outside an app nothing is made.
void cog_android_window_ask(const cog_window_changes *changes);

// cog's thread's, as each frame begins: reports the display read last on the UI thread, once per read. Outside an app
// none is read, so the display getters give 0.
void cog_android_display_follow(void);

// The window's scale read last: the configuration's density over 160, 1 outside an app. From any thread.
float cog_android_window_scale(void);

// ---- Android's input (architecture.md, Input and Platform code): platform/android/input.c's

// Called by each ANativeActivity_onCreate, on the UI thread: hooks the activity's input queue, which cog's thread
// attaches to its looper and reads, and has the keys' labels read again.
void cog_android_input_created(ANativeActivity *activity);

// The UI thread's, from run.c's onConfigurationChanged, as a keyboard comes or goes among other changes: cog's thread
// reads the keys' labels again.
void cog_android_input_configuration_changed(void);

// cog's thread's, at each frame's step 1 and as its looper finds input waiting: reads every event the activity's
// input queue holds, each handed to the IME first, then read as below and finished, handled for what cog reports and
// not for the rest, so the volume, media and power keys stay the phone's. A pad's events go to the gamepads: its
// joystick motions, and its keys cog_android_read_gamepad_key takes. A queue taken back lifts every finger down. Does
// nothing in a plain executable.
void cog_android_read_input(void);

// cog's thread's JNI environment, which run.c keeps attached to the VM: NULL in a plain executable.
JNIEnv *cog_android_main_thread_env(void);

// cog's thread's, as text input turns on or off: while it is on, each key going down or repeating types its character
// in its keyboard's KeyCharacterMap, a dead key's accent combined with the next, unless Ctrl or Meta is held. Turning
// it off drops an accent pending.
void cog_android_set_key_typing(bool enabled);

// Back going down, but for its repeats, or up, which cog_android_read_input finishes as handled, so the activity never
// finishes by itself: cog's thread's, run.c's. Let go, it is a close request, which platform_api->on_window_close's
// callback gets, or which quits with none.
void cog_android_back(bool down);

// The most pointers one motion event carries, Android's MAX_POINTERS.
constexpr uint32_t cog_android_pointer_limit = 16;

// A motion event's pointers as AMotionEvent's getters give them.
typedef struct cog_android_motion {
    int32_t action; // AMotionEvent_getAction's: AMOTION_EVENT_ACTION_*, with the index of the pointer it is about
    uint32_t pointer_count;                              // at most cog_android_pointer_limit
    int32_t pointer_ids[cog_android_pointer_limit];      // Android's, which it gives again once a pointer is up
    cog_vec2 pointer_positions[cog_android_pointer_limit]; // window pixels, the batch's latest
} cog_android_motion;

// Reads a pointer's motion as touches by its pointer id, which the shared input gives a fresh touch id each time it
// goes down: a down, a pointer down, a move of every pointer, an up or a pointer up of the one it is about, at its
// position, and a cancel lifting every finger down. Hovers and other actions are dropped. cog's thread's.
void cog_android_read_motion(const cog_android_motion *motion);

// A key event as AKeyEvent's getters give it.
typedef struct cog_android_key_event {
    int32_t action;       // AKEY_EVENT_ACTION_*
    int32_t key_code;     // AKEYCODE_*
    int32_t scan_code;    // the key's evdev code; 0 for none, as adb's input keyevent sends
    int32_t meta_state;   // AMETA_*
    int32_t repeat_count; // above 0 for the system's repeats
    int32_t device_id;    // AInputEvent_getDeviceId's: whose KeyCharacterMap types it
} cog_android_key_event;

// The key of a key event: by its scan code through the evdev table, else by its key code at its US place;
// COG_KEY_UNKNOWN where neither names one of cog's.
cog_key cog_android_key_of_event(int32_t scan_code, int32_t key_code);

// Reads a key event, and gives whether cog reports it, which finishes it as handled: Back, handed to
// cog_android_back, and every key cog_android_key_of_event places, going down, repeating or going up, a repeat never a
// press. What it types while key typing is on comes from its KeyCharacterMap, through JNI, so not in a plain
// executable. cog's thread's.
bool cog_android_read_key(const cog_android_key_event *event);

// ---- Android's gamepads (architecture.md, Input): platform/android/gamepads.c's
//
// An input device whose sources include the gamepad's or the joystick's is a pad. The NDK tells no device changes, so
// cog's thread lists the input devices through JNI at each frame's step 1, which InputDevice answers from a list the
// system keeps current: a new pad takes the lowest free slot, and a pad gone frees its slot. A pad's buttons come as
// key events, already mapped by Android's key layouts, and its sticks, triggers and hat as joystick motions.

// Whether an input device or event of sources is a pad's: they include AINPUT_SOURCE_GAMEPAD or
// AINPUT_SOURCE_JOYSTICK.
bool cog_android_is_gamepad_source(int32_t sources);

// cog's thread's: cog_run starts reading the pads as it starts and stops as it ends, disconnecting every pad; until
// started, polling does nothing and pads' events are dropped, so cog_test_run reads no real pad.
void cog_android_gamepads_start(void);
void cog_android_gamepads_stop(void);

// cog's thread's, at each frame's step 1: lists the input devices, connecting each new pad and each left out while
// slots were taken, and disconnecting each gone.
void cog_android_poll_gamepads(void);

// The standard button of a pad's key code: BUTTON_A to BUTTON_MODE as their names say, and the d-pad's; as SDL reads
// them, a pad's BACK is its back button, MENU its start and DPAD_CENTER its south. COG_GAMEPAD_BUTTON_COUNT for none.
cog_gamepad_button cog_android_gamepad_button_of_key_code(int32_t key_code);

// Reads a key event of a pad's source, and gives whether it is the pad's, which finishes it as handled, so B never
// becomes Back: each key code a standard button stands for goes down, but for its repeats, or up on the slot of the
// event's device; any other gamepad button, such as BUTTON_L2 beside its trigger's axis, is dropped. Other keys, such
// as a pad's volume, are left to cog_android_read_key. cog's thread's.
bool cog_android_read_gamepad_key(const cog_android_key_event *event);

// A joystick motion's axes, as AMotionEvent_getAxisValue gives them, the batch's latest.
typedef struct cog_android_gamepad_motion {
    int32_t device_id;
    float x, y, z, rz;                             // AXIS_X and AXIS_Y, the left stick, AXIS_Z and AXIS_RZ, the right
    float left_trigger, right_trigger, brake, gas; // AXIS_LTRIGGER, AXIS_RTRIGGER, AXIS_BRAKE and AXIS_GAS
    float hat_x, hat_y;                            // AXIS_HAT_X and AXIS_HAT_Y: -1, 0 or 1
} cog_android_gamepad_motion;

// Reads a pad's joystick motion onto the slot of its device: the sticks from -1 to 1, +Y down as Android gives them,
// each trigger the greater of its pair, and the hat's directions as the d-pad's presses and releases. cog's thread's.
void cog_android_read_gamepad_motion(const cog_android_gamepad_motion *motion);

// An input device as InputDevice describes it.
typedef struct cog_android_input_device {
    int32_t sources;         // getSources(): AINPUT_SOURCE_* bits
    char name[128];          // getName(), UTF-8, cut at a character's boundary
    uint32_t vibrator_count; // from API 31 its VibratorManager's vibrators, before 1 where getVibrator() has one
} cog_android_input_device;

// The one place the gamepads reach Android, on cog's thread through JNI: the real calls unless a test puts stand-ins
// in place. cog_android_list_input_devices writes the ids InputDevice.getDeviceIds() gives into ids, up to capacity,
// and gives how many it gave, 0 in a plain executable. cog_android_describe_input_device describes the device of id,
// false for one gone. cog_android_vibrate_input_device plays a one-shot VibrationEffect of milliseconds at amplitude,
// 1 to 255, on the device's vibrator at vibrator_index, of its vibrator_count, or cancels what it plays with
// milliseconds 0.
extern uint32_t (*cog_android_list_input_devices)(int32_t *ids, uint32_t capacity);
extern bool (*cog_android_describe_input_device)(int32_t id, cog_android_input_device *device);
extern void (*cog_android_vibrate_input_device)(int32_t id, uint32_t vibrator_index, int64_t milliseconds,
                                                int32_t amplitude);

// ---- Android's disks (architecture.md, Files: Disk roots)

// Takes what the disks need from the app's first activity, on the UI thread before main() starts, so every thread of
// cog's reads it unchanged: the application context's asset manager, which outlives every activity, the APK's path
// and the internal data path. platform/android/disk.c's, as are the two getters, which give NULL in a plain executable.
struct ANativeActivity;
struct AAssetManager;
void cog_android_disks_record(struct ANativeActivity *activity);
struct AAssetManager *cog_android_asset_manager(void);
const char *cog_android_apk_path(void);

// The read-only disk over the APK's assets at root, a path under assets/ that platform_api->fs_create_disk has checked:
// platform/android/assets.c's, as is the index below.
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

// ---- The safe area and the keyboard's area (architecture.md, Window): platform/android/insets.c's

// What covers the window at its edges, as CogActivity's insets listener tells it, in pixels: the cutout's and the bars',
// gesture zones and the keyboard left out, and the keyboard's apart.
typedef struct cog_android_insets {
    cog_insets cutout;     // the display cutout's
    cog_insets bars;       // the visible system bars'
    float keyboard_bottom; // the on-screen keyboard's, at the bottom edge; 0 while it is hidden
    // The window's sizes they are for: its metrics, {0, 0} at API 29, which tells none, so they fit any size; and the
    // decor view's size laid out with them, {0, 0} until its layout, which a window kept off the cutout or the bars is
    // smaller than its metrics by.
    cog_size window_size;
    cog_size laid_out_size;
} cog_android_insets;

// From any thread, the UI thread's listener among them: the insets as they now are, for the next
// cog_android_report_insets.
void cog_android_insets_told(const cog_android_insets *insets);

// The main thread's, which Android's begin_frame calls once per frame right after it reports the window's state:
// reports that state again with the safe area the insets told leave of its size, the window less the deeper of the
// cutout's and the bars' at each edge, and the keyboard's area, the strip of the window its inset covers at the bottom,
// where either differs. Android tells a turn's insets before its size, so insets told for other sizes wait for a report
// of one of theirs, those that fitted before kept meanwhile; with none told, as without CogActivity, the safe area is
// the whole window and the keyboard's area empty. Nothing is reported while the window's size reported is {0, 0}.
void cog_android_report_insets(void);

// ---- Typed text through CogActivity's field (architecture.md, Input and Platform code): platform/android/text.c's
//
// The field's watcher hands C each edit of its committed text and its composition, on the UI thread, which C records in
// order for the next frame: each code point deleted becomes a Backspace pressed and released, the text inserted is
// typed, and the last composition told is the composition.

// The UI thread's: the field deleted deleted code points and then inserted length bytes of UTF-8 at inserted, and its
// composition is now composition_length bytes of UTF-8 at composition, its selection from selection_start to
// selection_end in UTF-16 units from its start, turned to bytes.
void cog_android_record_text_edit(uint32_t deleted, const char *inserted, size_t length, const char *composition,
                                  size_t composition_length, uint32_t selection_start, uint32_t selection_end);
// The UI thread's: the keyboard's action key, which becomes Enter pressed and released.
void cog_android_record_action_key(void);
// The main thread's, at step 1: hands input what the field recorded since the last take, in order.
void cog_android_take_text_edits(void);

// The main thread's, as the window opens or applies its changes: text input turned on, off or to another kind, and the
// candidate area moved, if changes set them, which it asks the activity alive to follow; without CogActivity, or
// between activities, nothing is shown, and the next activity follows it as it is made.
void cog_android_apply_text_input(const cog_window_changes *changes);
// The InputType of text input's kind, as the last changes applied set it, 0 while it is off: what the field follows.
// From any thread.
int32_t cog_android_text_input_type(void);
// The candidate area's caret as the last changes applied set it, in window pixels: a line zero wide, at the caret's
// distance in from the area's left edge, with the area's top and height. What the field's input connection sends an IME
// that asks. From any thread.
cog_rect cog_android_text_input_caret(void);

// CogActivity's natives for its field, rows of activity.c's table: textInputType, textInputCaret, textEdited and
// actionKeyPressed.
jint cog_android_native_text_input_type(JNIEnv *env, jclass cog_activity);
jfloatArray cog_android_native_text_input_caret(JNIEnv *env, jclass cog_activity);
void cog_android_native_text_edited(JNIEnv *env, jclass cog_activity, jint deleted, jbyteArray inserted,
                                    jbyteArray composition, jint selection_start, jint selection_end);
void cog_android_native_action_key_pressed(JNIEnv *env, jclass cog_activity);
#endif

// ---- The api (architecture.md, Plugins): the functions cog_platform_builtin_plugin puts in platform's api, api.c's, each
// named platform_ and its field, in the struct's order, but for those above, the queue, the loop's time and frames,
// the size check and path validation, and resource_read, core's core_resource_read. Platform's own code calls them
// directly; every other module through platform_api, src/platform/api.h's.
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
cog_rect platform_get_window_keyboard_area(void);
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
void platform_set_text_input(cog_text_input kind);
const char *platform_get_text_input(void);
cog_text_composition platform_get_text_composition(void);
void platform_set_text_input_area(cog_rect area, float caret_x);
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
bool platform_is_gamepad_button_down(uint32_t slot, cog_gamepad_button button);
bool platform_is_gamepad_button_pressed(uint32_t slot, cog_gamepad_button button);
bool platform_is_gamepad_button_released(uint32_t slot, cog_gamepad_button button);
float platform_gamepad_get_axis(uint32_t slot, cog_gamepad_axis axis);
void platform_gamepad_rumble(uint32_t slot, float low, float high, float seconds);
void platform_on_gamepad_connect(cog_gamepad_fn fn, void *payload);
cog_platform_info platform_get_platform_info(void);
void platform_open_url(const char *url);
void platform_set_keep_awake(bool awake);
void platform_vibrate(float strength, float seconds);
void platform_fs_complete_read(cog_fs_request request, cog_fs_result result, cog_bytes data);
void platform_fs_complete_stat(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
void platform_fs_complete_list(cog_fs_request request, cog_fs_result result, const cog_fs_entry *entries, uint32_t count);
void platform_fs_complete(cog_fs_request request, cog_fs_result result);
cog_fs platform_fs_create_disk(const char *root);
cog_fs platform_fs_create_memory(cog_bytes pack);
cog_fs platform_fs_create_pack(const char *path);
cog_fs platform_fs_create(const cog_fs_reader *reader, void *payload);
void platform_fs_destroy(cog_fs fs);
cog_fs_rw platform_fs_rw_create_disk(const char *app_name, const char *root);
cog_fs_rw platform_fs_rw_create(const cog_fs_writer *writer, void *payload);
void platform_fs_rw_destroy(cog_fs_rw fs);
void platform_fs_mount_read_only(cog_fs fs, const char *mount_path, int32_t priority);
cog_fs platform_fs_get_default(void);
void platform_fs_mount_read_write(cog_fs_rw fs, const char *mount_path, int32_t priority);
void platform_fs_unmount(cog_fs fs);
void platform_fs_rw_unmount(cog_fs_rw fs);
cog_file platform_file_read(const char *path);
cog_file platform_file_stat(const char *path);
cog_file platform_file_list(const char *path);
cog_file platform_file_write(const char *path, cog_bytes data);
cog_file platform_file_remove(const char *path);
cog_file_state platform_file_poll(cog_file file);
cog_bytes platform_file_get_data(cog_file file);
cog_fs_entry platform_file_get_info(cog_file file);
const cog_fs_entry *platform_file_get_entries(cog_file file, uint32_t *count);
void platform_file_close(cog_file file);
double platform_clock(void);
cog_size platform_window_reported_size(void);
void platform_event_record(cog_event_fn fn, void *payload);
bool platform_log_write(cog_log_level level, const char *line);
// The loop, each system's own, in its run.c or run.m, which cog_run and cog_test_run call through the registry. Its
// object file holds the system's entry points too, so the struct naming these brings them into a static link whenever
// cog_platform_builtin_plugin is (architecture.md, Entry points).
void platform_run(void);
int platform_test_run(const cog_test_desc *given, cog_test_fn body, void *payload);

#endif // COG_PLATFORM_H
