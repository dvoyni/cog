// cog/plugins/platform.h: platform's api: the main loop, the window, input, platform info, the device,
// libraries loaded at run time, and what other plugins reach of platform. Transcribed from docs/api.md, platform; a
// change here changes api.md in the same commit.

#ifndef COG_PUBLIC_PLATFORM_H
#define COG_PUBLIC_PLATFORM_H

#include "../core.h"
#include "../math.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct cog_gfx_texture cog_gfx_texture;   // declared under gfx
typedef struct cog_test_desc cog_test_desc;   // declared in cog/test.h
typedef int (*cog_test_fn)(void *payload);     // declared in cog/test.h

// Main loop
typedef void (*cog_update_fn)(void *payload);   // one fixed step of 1/rate seconds; see set_update_rate
// Main thread, never during an update. target: the window's surface texture.
typedef void (*cog_render_fn)(void *payload, cog_gfx_texture target);

// Window
typedef enum cog_orientation { COG_ORIENTATION_ANY, COG_ORIENTATION_LANDSCAPE, COG_ORIENTATION_PORTRAIT } cog_orientation;

// Cursor; does not create the window
typedef enum cog_cursor {
    COG_CURSOR_ARROW, COG_CURSOR_TEXT, COG_CURSOR_HAND, COG_CURSOR_CROSSHAIR,
    COG_CURSOR_RESIZE_H, COG_CURSOR_RESIZE_V, COG_CURSOR_NOT_ALLOWED, COG_CURSOR_WAIT,
    COG_CURSOR_RESIZE_NORTHWEST_SOUTHEAST, COG_CURSOR_RESIZE_NORTHEAST_SOUTHWEST, COG_CURSOR_MOVE
} cog_cursor;

// Window events and lifecycle
typedef void (*cog_event_fn)(void *payload);
typedef void (*cog_window_resize_fn)(void *payload, cog_size size);
typedef void (*cog_window_focus_fn)(void *payload, bool focused);

// Keyboard: physical keys, named after their position on the US layout
typedef enum cog_key {
    COG_KEY_UNKNOWN,
    COG_KEY_A, COG_KEY_B, COG_KEY_C, COG_KEY_D, COG_KEY_E, COG_KEY_F, COG_KEY_G, COG_KEY_H, COG_KEY_I, COG_KEY_J,
    COG_KEY_K, COG_KEY_L, COG_KEY_M, COG_KEY_N, COG_KEY_O, COG_KEY_P, COG_KEY_Q, COG_KEY_R, COG_KEY_S, COG_KEY_T,
    COG_KEY_U, COG_KEY_V, COG_KEY_W, COG_KEY_X, COG_KEY_Y, COG_KEY_Z,
    COG_KEY_0, COG_KEY_1, COG_KEY_2, COG_KEY_3, COG_KEY_4, COG_KEY_5, COG_KEY_6, COG_KEY_7, COG_KEY_8, COG_KEY_9,
    COG_KEY_F1, COG_KEY_F2, COG_KEY_F3, COG_KEY_F4, COG_KEY_F5, COG_KEY_F6, COG_KEY_F7, COG_KEY_F8, COG_KEY_F9,
    COG_KEY_F10, COG_KEY_F11, COG_KEY_F12,
    COG_KEY_ESCAPE, COG_KEY_ENTER, COG_KEY_TAB, COG_KEY_BACKSPACE, COG_KEY_SPACE,
    COG_KEY_INSERT, COG_KEY_DELETE, COG_KEY_HOME, COG_KEY_END, COG_KEY_PAGE_UP, COG_KEY_PAGE_DOWN,
    COG_KEY_LEFT, COG_KEY_RIGHT, COG_KEY_UP, COG_KEY_DOWN,
    COG_KEY_GRAVE, COG_KEY_MINUS, COG_KEY_EQUAL, COG_KEY_LEFT_BRACKET, COG_KEY_RIGHT_BRACKET, COG_KEY_BACKSLASH,
    COG_KEY_INTL_BACKSLASH,   // the key ISO keyboards add between left Shift and Z
    COG_KEY_SEMICOLON, COG_KEY_APOSTROPHE, COG_KEY_COMMA, COG_KEY_PERIOD, COG_KEY_SLASH,
    COG_KEY_LEFT_SHIFT, COG_KEY_RIGHT_SHIFT, COG_KEY_LEFT_CTRL, COG_KEY_RIGHT_CTRL,
    COG_KEY_LEFT_ALT, COG_KEY_RIGHT_ALT, COG_KEY_LEFT_SUPER, COG_KEY_RIGHT_SUPER, COG_KEY_MENU,
    COG_KEY_CAPS_LOCK, COG_KEY_NUM_LOCK, COG_KEY_SCROLL_LOCK, COG_KEY_PRINT_SCREEN, COG_KEY_PAUSE,
    COG_KEY_KP_0, COG_KEY_KP_1, COG_KEY_KP_2, COG_KEY_KP_3, COG_KEY_KP_4, COG_KEY_KP_5, COG_KEY_KP_6, COG_KEY_KP_7,
    COG_KEY_KP_8, COG_KEY_KP_9,
    COG_KEY_KP_DECIMAL, COG_KEY_KP_DIVIDE, COG_KEY_KP_MULTIPLY, COG_KEY_KP_SUBTRACT, COG_KEY_KP_ADD, COG_KEY_KP_ENTER,
    COG_KEY_COUNT
} cog_key;

// Mouse: window pixels, origin at the top left
typedef enum cog_mouse_button {
    COG_MOUSE_LEFT, COG_MOUSE_RIGHT, COG_MOUSE_MIDDLE, COG_MOUSE_BACK, COG_MOUSE_FORWARD,
    COG_MOUSE_BUTTON_COUNT
} cog_mouse_button;

// Touch
typedef struct cog_touch {
    uint64_t id;          // same while the finger is down; never reused
    cog_vec2 position;    // window pixels
    bool     pressed;     // went down since the previous update
    bool     released;    // lifted since the previous update; listed this one last time
} cog_touch;

// Ordered input: the update's events in the order they happened, beside the snapshot. A finger driving the mouse is
// listed once, mouse set. A focus loss cancels every key, button and finger held, as does a cancelled touch its finger,
// and turning touch driving the mouse off cancels the left button the finger held, touch 0. A key held lists its press,
// the system's repeats and its release, and typed text comes between them as the system types it. A wheel's turn is the
// mouse's, at its position; precise where the system says it comes from a precise device, as macOS, Wayland and the web
// do, and elsewhere where it turned a fraction of a notch. A key an IME takes is withheld: neither listed nor read
// pressed. Each change of the composition is listed, after the text it commits.
typedef enum cog_input_event_kind {
    COG_INPUT_POINTER_PRESS, COG_INPUT_POINTER_RELEASE, COG_INPUT_POINTER_MOVE,
    COG_INPUT_POINTER_CANCEL,   // a hold lost without a release
    COG_INPUT_KEY_PRESS, COG_INPUT_KEY_REPEAT, COG_INPUT_KEY_RELEASE,
    COG_INPUT_KEY_CANCEL,       // a key held as focus is lost
    COG_INPUT_TEXT,             // typed text
    COG_INPUT_WHEEL,            // a turn of the wheel, by notches
    COG_INPUT_COMPOSITION,      // the composition changed, whole: "" once committed or cancelled
} cog_input_event_kind;

#define COG_MODIFIER_SHIFT (1u << 0)
#define COG_MODIFIER_CTRL  (1u << 1)
#define COG_MODIFIER_ALT   (1u << 2)
#define COG_MODIFIER_SUPER (1u << 3)

typedef struct cog_input_event {
    uint8_t  kind;       // cog_input_event_kind
    uint8_t  button;     // cog_mouse_button; a finger's is the left one
    bool     mouse;      // the mouse's: its own, or the first finger's while it drives the mouse
    uint64_t touch;      // the finger's cog_touch id; 0 for the mouse's own
    cog_vec2 position;   // window pixels; a move the cursor lock keeps in place is not listed
    uint8_t modifiers;   // COG_MODIFIER_* bits in force
    uint16_t key;        // a key event's cog_key
    const char *text;    // typed text's UTF-8, terminated, control characters dropped, or the composition's; NULL for the other kinds
    cog_vec2 notches;    // the wheel's turn; +Y = away from the user, +X = right
    bool precise;        // the wheel's turn came from a precise device, such as a trackpad
    uint32_t selection_start, selection_end;   // the composition's caret or selected range in text, in bytes
} cog_input_event;

// Gamepads: four slots, one standard layout. On macOS, pads are read once the window is open; on the web, a pad
// connects only once it has been used on the page, as browsers show it.
#define COG_GAMEPAD_COUNT 4

typedef enum cog_gamepad_button {
    COG_GAMEPAD_SOUTH, COG_GAMEPAD_EAST, COG_GAMEPAD_WEST, COG_GAMEPAD_NORTH,   // Xbox A B X Y
    COG_GAMEPAD_LEFT_SHOULDER, COG_GAMEPAD_RIGHT_SHOULDER,
    COG_GAMEPAD_LEFT_STICK, COG_GAMEPAD_RIGHT_STICK,                             // stick clicks
    COG_GAMEPAD_BACK, COG_GAMEPAD_START, COG_GAMEPAD_GUIDE,
    COG_GAMEPAD_DPAD_UP, COG_GAMEPAD_DPAD_DOWN, COG_GAMEPAD_DPAD_LEFT, COG_GAMEPAD_DPAD_RIGHT,
    COG_GAMEPAD_BUTTON_COUNT
} cog_gamepad_button;

typedef enum cog_gamepad_axis {
    COG_GAMEPAD_LEFT_X, COG_GAMEPAD_LEFT_Y, COG_GAMEPAD_RIGHT_X, COG_GAMEPAD_RIGHT_Y,   // -1..1, +Y = down
    COG_GAMEPAD_LEFT_TRIGGER, COG_GAMEPAD_RIGHT_TRIGGER,                               // 0..1
    COG_GAMEPAD_AXIS_COUNT
} cog_gamepad_axis;

// Whose button art a pad's player most likely expects, not who made the pad: the buttons stay by position.
typedef enum cog_gamepad_family {
    COG_GAMEPAD_FAMILY_UNKNOWN,   // cog cannot tell, or the slot has no pad: the game picks its own art
    COG_GAMEPAD_FAMILY_XBOX,
    COG_GAMEPAD_FAMILY_PLAYSTATION,
    COG_GAMEPAD_FAMILY_SWITCH,
    COG_GAMEPAD_FAMILY_STEAM,     // the Steam Deck's own controls and the Steam Controllers
    COG_GAMEPAD_FAMILY_COUNT
} cog_gamepad_family;

// Event: a gamepad connected or disconnected
typedef void (*cog_gamepad_fn)(void *payload, uint32_t slot, bool connected);

// Platform info
typedef enum cog_platform {
    COG_PLATFORM_WINDOWS, COG_PLATFORM_LINUX, COG_PLATFORM_MACOS,
    COG_PLATFORM_IOS, COG_PLATFORM_ANDROID, COG_PLATFORM_WEB
} cog_platform;

// Strings are owned by the engine and stay valid until cog_run returns. Unknown values are "" or 0.
typedef struct cog_platform_info {
    cog_platform platform;
    const char  *os_name;         // "Windows", "Android", ...; on web, the user's OS when the browser tells
    const char  *os_version;
    const char  *device_vendor;   // "Apple", "Samsung", ...
    const char  *device_name;     // model
    const char  *cpu_name;
    uint32_t     cpu_cores;       // logical cores
    const char  *gpu_vendor;      // "" until the window, and with it the GPU device, exists, and without gfx
    const char  *gpu_name;
    uint64_t     ram_total;       // bytes
    uint64_t     ram_available;   // bytes, when the info was taken
} cog_platform_info;

typedef struct cog_platform_api {
    // Main loop.
    COG_THREADSAFE void (*quit)(void);   // cog_run returns once the running update ends and the writes in flight complete
    COG_THREADSAFE void (*on_update)(cog_update_fn fn, void *payload);   // NULL stops updates
    COG_THREADSAFE void (*on_render)(cog_render_fn fn, void *payload);   // NULL = default: every scene with scene_api->render_forward
    // Updates per second, each one fixed step of 1/rate seconds. Behind schedule, the updates due run back to back;
    // lag beyond max_lag seconds is dropped, so the game slows down rather than spiralling. rate 0 = 60; max_lag 0 = 0.25.
    COG_THREADSAFE void (*set_update_rate)(float rate, float max_lag);

    // Window setters; the first one called creates the window.
    COG_THREADSAFE void (*set_window_title)(const char *title);   // the string is copied; default: empty
    COG_THREADSAFE void (*set_window_size)(cog_size size);   // desktop and web only; until set, the window opens at 1280×720 pixels
    COG_THREADSAFE void (*set_window_min_size)(cog_size size);   // desktop only; default: none; a smaller window grows to it
    COG_THREADSAFE void (*set_window_resizable)(bool resizable);   // desktop only; default: true
    COG_THREADSAFE void (*set_window_fullscreen)(bool fullscreen);   // reads true once the system has entered it
    COG_THREADSAFE void (*set_window_orientation)(cog_orientation orientation);   // mobile only; default: any

    COG_THREADSAFE bool (*is_window_created)(void);
    COG_THREADSAFE cog_size (*get_window_size)(void);
    COG_THREADSAFE bool (*is_window_fullscreen)(void);
    COG_THREADSAFE cog_rect (*get_window_safe_area)(void);   // pixels not covered by notches, rounded corners or system bars

    // Cursor; does not create the window.
    COG_THREADSAFE void (*set_cursor)(cog_cursor cursor);   // default: arrow
    COG_THREADSAFE cog_cursor (*get_cursor)(void);   // the shape last set, at once
    COG_THREADSAFE void (*set_cursor_visible)(bool visible);   // over the window; default: true
    COG_THREADSAFE void (*set_cursor_locked)(bool locked);   // hidden, held in place; mouse delta keeps working
    COG_THREADSAFE bool (*is_cursor_locked)(void);   // the user or the OS can release a lock

    // Display the window is on, or the main display when there is no window.
    COG_THREADSAFE cog_size (*get_display_size)(void);
    COG_THREADSAFE float (*get_display_refresh_rate)(void); // Hz; a game that wants an update per display frame sets its rate from it

    // Events. Each setter replaces the previous callback; NULL removes it.
    COG_THREADSAFE void (*on_window_close)(cog_event_fn fn, void *payload);   // while set, closing does not quit
    COG_THREADSAFE void (*on_window_resize)(cog_window_resize_fn fn, void *payload);
    COG_THREADSAFE void (*on_window_focus)(cog_window_focus_fn fn, void *payload);
    COG_THREADSAFE void (*on_app_suspend)(cog_event_fn fn, void *payload);   // save now: the writes started are waited for; updates stop after it
    COG_THREADSAFE void (*on_app_resume)(cog_event_fn fn, void *payload);
    COG_THREADSAFE void (*on_app_low_memory)(cog_event_fn fn, void *payload);

    // State.
    COG_THREADSAFE bool (*has_window_focus)(void);
    COG_THREADSAFE bool (*is_window_minimized)(void);
    COG_THREADSAFE float (*get_window_scale)(void);   // display scale factor; sizes stay in pixels

    // Keyboard.
    COG_THREADSAFE bool (*is_key_down)(cog_key key);
    COG_THREADSAFE bool (*is_key_pressed)(cog_key key);
    COG_THREADSAFE bool (*is_key_released)(cog_key key);
    COG_THREADSAFE bool (*is_key_repeated)(cog_key key);   // the system repeated the held key since the previous update; a repeat is never a press
    COG_THREADSAFE const char *(*key_get_label)(cog_key key);   // UTF-8 label in the current layout, or the US name, such as "F1", of a key typing nothing; valid until the next update

    // Mouse.
    COG_THREADSAFE bool (*is_mouse_button_down)(cog_mouse_button button);
    COG_THREADSAFE bool (*is_mouse_button_pressed)(cog_mouse_button button);
    COG_THREADSAFE bool (*is_mouse_button_released)(cog_mouse_button button);
    COG_THREADSAFE cog_vec2 (*get_mouse_position)(void);
    COG_THREADSAFE cog_vec2 (*get_mouse_delta)(void);   // movement since the previous update; works while the cursor is locked
    COG_THREADSAFE cog_vec2 (*get_mouse_wheel)(void);   // notches since the previous update; +Y = away from the user, +X = right

    // Touch.
    COG_THREADSAFE const cog_touch *(*get_touches)(uint32_t *count);   // valid until the update returns
    COG_THREADSAFE void (*set_touch_drives_mouse)(bool enabled);   // default on: the first finger drives the mouse
    // The first finger is one that goes down while no other is down: it moves the mouse and holds the left button until
    // it lifts, and a finger down beside it never takes over. Turned off, a finger holding the left button lets it go.

    // Ordered input.
    COG_THREADSAFE const cog_input_event *(*get_input_events)(uint32_t *count);   // valid until the next update

    // Gamepads.
    COG_THREADSAFE bool (*is_gamepad_connected)(uint32_t slot);
    COG_THREADSAFE const char *(*gamepad_get_name)(uint32_t slot);   // device name; valid until the next update
    COG_THREADSAFE cog_gamepad_family (*gamepad_get_family)(uint32_t slot);   // whose button art to show, a best guess; it can change while the pad stays connected, so read it as you draw
    COG_THREADSAFE bool (*is_gamepad_button_down)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_pressed)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_released)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE float (*gamepad_get_axis)(uint32_t slot, cog_gamepad_axis axis);   // raw, no dead zone
    COG_THREADSAFE void (*gamepad_rumble)(uint32_t slot, float low, float high, float seconds);   // strengths clamped to 0..1, seconds below 0 read as 0; at the next frame; ignored by a pad without motors, as DirectInput's on Windows
    COG_THREADSAFE void (*on_gamepad_connect)(cog_gamepad_fn fn, void *payload);

    // Platform info.
    COG_THREADSAFE cog_platform_info (*get_platform_info)(void);

    // Device.
    COG_THREADSAFE void (*set_keep_awake)(bool awake);   // default true: the screen does not sleep while the game runs
    COG_THREADSAFE void (*vibrate)(float strength, float seconds);   // phone haptics; strength 0..1; nothing where unsupported

    // Libraries loaded at run time.
    // A library by its plain file name, such as "libsteam_api.so", from where cogtool puts it, then from the registered
    // folders' lib/; NULL, with every path tried logged, where it is not found, and always on the web and iOS, where
    // libraries are linked statically. Works in main() before cog_run too. Never unloaded.
    COG_THREADSAFE void *(*library_load)(const char *name);
    COG_THREADSAFE void *(*library_get_symbol)(void *library, const char *name);   // NULL, logging nothing, where it has none

    // Tests: cog_test_run's body drives the engine with these, in place of cog_run's loop.
    // One display frame: the injected events, every update due (waited for), a round of background jobs, render
    // and present, which draws what the updates left. Time advances by frame_time, and the updates due are those whose
    // slots fall within it. false once the engine has quit; the step whose update quit renders nothing.
    bool (*test_step)(void);

    COG_THREADSAFE void (*test_lose_device)(void);   // the device is lost at the next step, or the next frame under cog_run, as a real loss

    // Injected events: queued as if the system sent them; the next step's update sees them. No real gamepad is read.
    // Those of input, down to test_gamepad_axis, work under cog_run too, on the main thread while the loop runs, outside
    // an update: in the render callback or a plugin's lifetime. They mix with the player's, and the next update to run
    // sees them, paused or not.
    void (*test_key_down)(cog_key key);                        // of a key already down: the system's repeat
    void (*test_key_up)(cog_key key);
    void (*test_text)(const char *utf8);                       // typed text, as an IME commits it
    void (*test_composition)(const char *utf8, uint32_t start, uint32_t end);   // the IME's composition, whole, its caret or range in bytes; "" ends it
    void (*test_mouse_move)(cog_vec2 position);                // window pixels; the delta is the move from the last
    void (*test_mouse_button_down)(cog_mouse_button button);
    void (*test_mouse_button_up)(cog_mouse_button button);
    // A wheel's turn of a fraction of a notch on either axis is listed precise, as on a system that does not tell.
    void (*test_mouse_wheel)(cog_vec2 notches);                // +Y = away from the user, +X = right
    void (*test_touch_down)(uint64_t id, cog_vec2 position);
    void (*test_touch_move)(uint64_t id, cog_vec2 position);
    void (*test_touch_up)(uint64_t id);
    void (*test_gamepad_connect)(uint32_t slot, cog_gamepad_family family);   // into a slot without a pad: named "", without motors
    void (*test_gamepad_disconnect)(uint32_t slot);            // this and the three below: of an injected pad, not a real one
    void (*test_gamepad_button_down)(uint32_t slot, cog_gamepad_button button);
    void (*test_gamepad_button_up)(uint32_t slot, cog_gamepad_button button);
    void (*test_gamepad_axis)(uint32_t slot, cog_gamepad_axis axis, float value);
    void (*test_window_resize)(cog_size size);
    void (*test_window_focus)(bool focused);
    void (*test_window_close)(void);                           // the user asked to close it
    void (*test_window_minimize)(bool minimized);
    void (*test_window_scale)(float scale);
    void (*test_window_safe_area)(cog_rect area);
    void (*test_window_keyboard_area)(cog_rect area);
    void (*test_app_suspend)(void);
    void (*test_app_resume)(void);
    void (*test_app_low_memory)(void);

    // What other plugins reach of platform, as cog's gfx, audio, scene and ui do, so a plugin in their place does the
    // same. The main thread's queue: fn runs on the main thread, before the next render, after the work queued before
    // it, with a copy of size bytes from data, aligned for any C type, which lives until fn returns. It runs as the
    // next frame starts, or while this frame's updates run or once they have ended, whichever comes first: so what an
    // update queues may run beside the rest of that update, and touches nothing the update does without a lock. Work
    // queued before cog_run runs in its first frame, before the first update and render.
    COG_THREADSAFE void (*loop_queue)(void (*fn)(void *data), const void *data, size_t size);
    // The loop's clock less the time spent suspended or paused, each update of a step moving it by its length.
    COG_THREADSAFE double (*loop_time)(void);
    uint64_t (*loop_frames)(void);   // the main thread's: the frames, or cog_test_run's steps, begun so far
    COG_THREADSAFE double (*clock)(void);   // the loop's clock, in seconds: core_api->get_time, or the steps' time under cog_test_run
    cog_size (*window_reported_size)(void);   // the main thread's: the window's size as the system last reported it, not the snapshot's
    COG_THREADSAFE bool (*size_ok)(const char *call, cog_size size);   // whether both sides are above 0; if not, fails call
    // The main thread's: records an event, delivered with the system's in the order they were recorded: fn is called
    // with payload on the update's thread at the start of the next update, before the update callback.
    void (*event_record)(cog_event_fn fn, void *payload);
    // The system log's output: writes line, "LEVEL: message", to the system's own log, where it keeps one beside the
    // console: logcat in an Android app, in the console's place, which it returns true for; the unified log on iOS. False
    // where the console still gets the line, which core's default output then writes it to.
    COG_THREADSAFE bool (*log_write)(cog_log_level level, const char *line);
    // Whether call runs where the tests' calls but input's may, in cog_test_run's body, outside callbacks and jobs; if
    // not, fails call. Checked by what a plugin gives tests, as audio's test_render.
    bool (*test_body_ok)(const char *call);
    // Whether cog_test_run's desc asked for no_audio, from its start on; false under cog_run. What plays sound asks it
    // as the loop starts, and then opens no audio device.
    bool (*is_test_without_audio)(void);

    // The loop: cog_run calls run, and cog_test_run test_run with its arguments, so the loop is the registered
    // platform's, and a plugin wrapping them sees each arrive. cog_run and cog_test_run call these; a game does not.
    void (*run)(void);
    int (*test_run)(const cog_test_desc *desc, cog_test_fn body, void *payload);

    // The loop paused: its updates stop, and nothing else does, so the window, drawing, loading and the plugins'
    // lifetimes go on, and the window's and the app's events are still delivered. Asked while an update runs, it holds
    // once that one ends. Each pause and each resume logs a line; one of a loop paused already, or running, does nothing.
    COG_THREADSAFE void (*loop_pause)(void);
    // Pauses a loop that runs, then has updates run, one a frame drawn, added to those left of a step before, the loop
    // paused still after them; with no update callback there is none to run, so it is over at once.
    COG_THREADSAFE void (*loop_step)(uint32_t updates);
    COG_THREADSAFE void (*loop_resume)(void);   // drops what is left of a step; no update is owed for the time paused
    COG_THREADSAFE bool (*is_loop_paused)(void);   // true while a step runs too
    COG_THREADSAFE uint32_t (*loop_get_steps_left)(void);   // the updates of a step not yet begun; 0 once the last has
    COG_THREADSAFE bool (*has_update_callback)(void);   // whether on_update gave one; with none no update runs, so none is waited for

    // An injected gamepad, called where test_gamepad_connect may be, into the first slot without a pad: that slot, or
    // COG_GAMEPAD_COUNT where each has one.
    uint32_t (*test_gamepad_connect_free_slot)(cog_gamepad_family family);
} cog_platform_api;

#define COG_PLATFORM_API         "cog.platform"
#define COG_PLATFORM_API_VERSION COG_VERSION_NUM(2, 1, 0)

static inline const cog_platform_api *cog_platform_api_get(void);   // the registered platform at this header's version, or NULL

// Calls the registered platform's run; without core or platform registered, ends the process saying why. If the engine
// cannot start or go on (no GPU device, no window), it logs the error and exits the process with code 1.
COG_API void cog_run(void);   // called once from the game's main(), after the composition; see architecture.md

// Registers platform's plugin, which cog_plugin_register_builtins does after core's: cog's platform, under
// COG_PLATFORM_API, its files, under COG_FS_API, its language, under COG_LOCALE_API, its links, under COG_BROWSER_API,
// and its text input, under COG_TEXT_INPUT_API, each in the place of whatever is there. Requires core.
COG_API void cog_platform_builtin_register(void);

// Registers headless platform's plugin, called in the builtin's place, never after it, and under the same names: a
// platform that has no window system, for a server, a tool or a test with none. Its window is virtual, 1280×720 until
// set, and its frames render into gfx's offscreen target; its input is only what is injected, by a test or by an agent;
// its files, platform info and language are the machine's own; its links open nothing. On desktop, under cog_run,
// SIGINT, SIGTERM and the Windows console's close do what a window's close button does: on_window_close's callback, or
// a quit. Each of cog_run's frames runs one update, so on the web a rate above the display's slows the game down; in
// single-thread mode a background budget above 0 bounds no frame. Requires core.
COG_API void cog_platform_headless_register(void);

// Registers platform's tools for an agent, which pause the loop, step it and resume it, send input and tell what is
// held: platform_pause, platform_step, platform_resume, platform_input and platform_input_state (see MCP in
// architecture.md). Called before cog_run, after cog_mcp_builtin_register, without which it ends the process with a
// fatal log. cog_plugin_register_builtin_mcp_tools calls it where platform is registered.
COG_API void cog_platform_mcp_register(void);

static inline const cog_platform_api *cog_platform_api_get(void) {
    return (const cog_platform_api *)cog_api_get(COG_PLATFORM_API, COG_PLATFORM_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLATFORM_H
