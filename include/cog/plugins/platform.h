// cog/plugins/platform.h: platform's api: the main loop, the window, input, platform info, the device and files, and
// what other plugins reach of platform. Transcribed from docs/api.md, platform; a change here changes api.md in the
// same commit.

#ifndef COG_PUBLIC_PLATFORM_H
#define COG_PUBLIC_PLATFORM_H

#include "core.h"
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

// Text input's kinds: each chooses the on-screen keyboard and what the IME offers, where the system has kinds
typedef enum cog_text_input {
    COG_TEXT_INPUT_OFF,
    COG_TEXT_INPUT_TEXT, COG_TEXT_INPUT_NUMBER, COG_TEXT_INPUT_DECIMAL, COG_TEXT_INPUT_EMAIL, COG_TEXT_INPUT_URL,
    COG_TEXT_INPUT_PASSWORD
} cog_text_input;

// The composition: the text an IME is composing and has not committed, whole, as it stands when the update starts
typedef struct cog_text_composition {
    const char *text;           // UTF-8, terminated; "" for none; valid until the update returns
    uint32_t selection_start;   // the caret, or the selected range, in bytes into text; equal for a caret
    uint32_t selection_end;
} cog_text_composition;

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
    const char  *locale;          // the user's preferred language, e.g. "en-US"
} cog_platform_info;

// File systems
typedef struct cog_fs         { uint64_t id; } cog_fs;      // read-only
typedef struct cog_fs_rw      { uint64_t id; } cog_fs_rw;   // read-write
typedef struct cog_fs_request { uint64_t id; } cog_fs_request;

typedef enum cog_fs_result { COG_FS_OK, COG_FS_NOT_FOUND, COG_FS_ERROR } cog_fs_result;

typedef struct cog_fs_entry {
    const char *name;      // for list: the name inside the directory; for stat: NULL
    bool        is_directory;
    uint64_t    size;      // bytes; 0 for directories
} cog_fs_entry;

// Callbacks of a game-provided file system. Each operation is started by the engine and finished by the
// backend calling the matching fs_complete_* function, at once or later, from any thread. The path it is given
// stays valid until then.
typedef struct cog_fs_reader {
    COG_THREADSAFE void (*read)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*stat)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*list)(void *payload, cog_fs_request request, const char *path);
    COG_THREADSAFE void (*release)(void *payload, cog_fs_request request);   // frees data handed over by a read; may be NULL
                   void (*destroy)(void *payload);                           // called once no request is pending; may be NULL
} cog_fs_reader;

typedef struct cog_fs_writer {
    cog_fs_reader reader;
    COG_THREADSAFE void (*write)(void *payload, cog_fs_request request, const char *path, cog_bytes data);   // data valid until completed
    COG_THREADSAFE void (*remove)(void *payload, cog_fs_request request, const char *path);
} cog_fs_writer;

// Files
typedef struct cog_file { uint64_t id; } cog_file;

typedef enum cog_file_state { COG_FILE_PENDING, COG_FILE_READY, COG_FILE_NOT_FOUND, COG_FILE_FAILED } cog_file_state;

// resource_read's callback: see resource_read.
typedef COG_THREADSAFE void (*cog_resource_read_fn)(void *payload, cog_resource res, cog_file_state state, cog_bytes data);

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
    COG_THREADSAFE cog_rect (*get_window_keyboard_area)(void);   // pixels the on-screen keyboard covers; empty where none shows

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

    // Text: UTF-8 typed since the previous update, without control keys; valid until the update returns
    COG_THREADSAFE void (*set_text_input)(cog_text_input kind);   // default off; on enables the IME, shows the on-screen keyboard
    COG_THREADSAFE const char *(*get_text_input)(void);

    // The composition.
    COG_THREADSAFE cog_text_composition (*get_text_composition)(void);
    COG_THREADSAFE void (*set_text_input_area)(cog_rect area, float caret_x);   // window pixels: the field's line, the caret in from its left; places the candidates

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
    COG_THREADSAFE bool (*is_gamepad_button_down)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_pressed)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE bool (*is_gamepad_button_released)(uint32_t slot, cog_gamepad_button button);
    COG_THREADSAFE float (*gamepad_get_axis)(uint32_t slot, cog_gamepad_axis axis);   // raw, no dead zone
    COG_THREADSAFE void (*gamepad_rumble)(uint32_t slot, float low, float high, float seconds);   // strengths clamped to 0..1, seconds below 0 read as 0; at the next frame; ignored by a pad without motors, as DirectInput's on Windows
    COG_THREADSAFE void (*on_gamepad_connect)(cog_gamepad_fn fn, void *payload);

    // Platform info.
    COG_THREADSAFE cog_platform_info (*get_platform_info)(void);

    // Device.
    COG_THREADSAFE void (*open_url)(const char *url);   // system browser, url with its scheme ("https:"); on web a new tab, at the next click or key press, of the last url asked
    COG_THREADSAFE void (*set_keep_awake)(bool awake);   // default true: the screen does not sleep while the game runs
    COG_THREADSAFE void (*vibrate)(float strength, float seconds);   // phone haptics; strength 0..1; nothing where unsupported

    // File systems: a game-provided one's backend completes each operation.
    COG_THREADSAFE void (*fs_complete_read)(cog_fs_request request, cog_fs_result result, cog_bytes data);   // data valid until released
    COG_THREADSAFE void (*fs_complete_stat)(cog_fs_request request, cog_fs_result result, cog_fs_entry info);
    COG_THREADSAFE void (*fs_complete_list)(cog_fs_request request, cog_fs_result result,
        const cog_fs_entry *entries, uint32_t count);   // copied by the engine
    COG_THREADSAFE void (*fs_complete)(cog_fs_request request, cog_fs_result result);   // write and remove

    // Read-only file systems. Destroying one unmounts it; it is freed once no request is pending.
    COG_THREADSAFE cog_fs (*fs_create_disk)(const char *root);   // native: a folder; web: HTTP from a base URL, fetching each read; cannot list
    COG_THREADSAFE cog_fs (*fs_create_memory)(cog_bytes pack);   // a pack file in memory; must stay valid until destroyed; 0 if malformed
    COG_THREADSAFE cog_fs (*fs_create_pack)(const char *path);   // a pack read through the file space on its first operation, past every pack file system, then held in memory
    COG_THREADSAFE cog_fs (*fs_create)(const cog_fs_reader *reader, void *payload);   // the struct is copied
    COG_THREADSAFE void (*fs_destroy)(cog_fs fs);

    // Read-write file systems
    // root is relative to the app's user data folder; NULL app_name means "cog-engine". Web: an IndexedDB database named after the app.
    COG_THREADSAFE cog_fs_rw (*fs_rw_create_disk)(const char *app_name, const char *root);
    // A disk root that is absolute or contains .., or an app name that is empty or contains / or .., makes its create return 0,
    // with the reason in core_api->get_last_error; on Windows, so does either holding \ or :, a separator and a drive there.
    COG_THREADSAFE cog_fs_rw (*fs_rw_create)(const cog_fs_writer *writer, void *payload);   // the struct is copied
    COG_THREADSAFE void (*fs_rw_destroy)(cog_fs_rw fs);

    // Mounting. A file system is mounted at most once; mounting it again moves it.
    // Higher priority is asked first; with equal priority, the later mount is asked first.
    COG_THREADSAFE void (*fs_mount_read_only)(cog_fs fs, const char *mount_path, int32_t priority);
    COG_THREADSAFE cog_fs (*fs_get_default)(void);   // the read-only disk cog mounts at the root at start, priority 0; unmount it for another layout
    COG_THREADSAFE void (*fs_mount_read_write)(cog_fs_rw fs, const char *mount_path, int32_t priority);   // also readable
    COG_THREADSAFE void (*fs_unmount)(cog_fs fs);
    COG_THREADSAFE void (*fs_rw_unmount)(cog_fs_rw fs);

    // One file space made of all mounts. Paths include mount paths, e.g. "saves/slot1.bin".
    COG_THREADSAFE cog_file (*file_read)(const char *path);   // first mount that has the file
    COG_THREADSAFE cog_file (*file_stat)(const char *path);   // first mount that has the path
    COG_THREADSAFE cog_file (*file_list)(const char *path);   // merged from all matching mounts
    COG_THREADSAFE cog_file (*file_write)(const char *path, cog_bytes data);   // data is copied; first matching read-write mount
    COG_THREADSAFE cog_file (*file_remove)(const char *path);   // first matching read-write mount
    // A path that is absolute or contains .. makes any of them return 0, with the reason in core_api->get_last_error.
    // Paths are UTF-8. On Windows, a disk file system fails a path holding \ or :, logging why.

    COG_THREADSAFE cog_file_state (*file_poll)(cog_file file);   // file 0 reads COG_FILE_FAILED

    // Inside a loader: reads a file through the file space for res's id. fn runs as a background job item, as the loader
    // does, and gets the bytes, valid during the call, or the NOT_FOUND or FAILED state, and does the rest; the reads it
    // starts and the ids it gets count for the id too. Unloading the id while the read is pending closes it, and fn is
    // not called. Outside res's id's loader and read callbacks, or with a path that is absolute or contains .., it does
    // nothing and sets the last error.
    COG_THREADSAFE void (*resource_read)(cog_resource res, const char *path, cog_resource_read_fn fn, void *payload);

    // Results, valid once READY, until closed
    COG_THREADSAFE cog_bytes (*file_get_data)(cog_file file);   // after a read
    COG_THREADSAFE cog_fs_entry (*file_get_info)(cog_file file);   // after a stat
    COG_THREADSAFE const cog_fs_entry *(*file_get_entries)(cog_file file, uint32_t *count);   // after a list

    COG_THREADSAFE void (*file_close)(cog_file file);   // releases the results, or abandons a pending operation

    // Tests: cog_test_run's body drives the engine with these, in place of cog_run's loop.
    // One display frame: the injected events, every update due (waited for), a round of background jobs, render
    // and present, which draws what the updates left. Time advances by frame_time, and the updates due are those whose
    // slots fall within it. false once the engine has quit; the step whose update quit renders nothing.
    bool (*test_step)(void);

    COG_THREADSAFE void (*test_lose_device)(void);   // the device is lost at the next step, or the next frame under cog_run, as a real loss

    // Injected events: queued as if the system sent them; the next step's update sees them. No real gamepad is read.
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
    void (*test_gamepad_connect)(uint32_t slot);               // into a slot without a pad: named "", without motors
    void (*test_gamepad_disconnect)(uint32_t slot);            // this and the three below: of a slot with a pad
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
    // same. The main thread's queue: fn runs on the main thread at the start of the next frame, after the work queued
    // before it, with a copy of size bytes from data, aligned for any C type, which lives until fn returns. Work queued
    // before cog_run runs in its first frame, before the first update and render.
    COG_THREADSAFE void (*loop_queue)(void (*fn)(void *data), const void *data, size_t size);
    double (*loop_time)(void);   // the main thread's or an update's: the loop's clock less the time spent suspended
    uint64_t (*loop_frames)(void);   // the main thread's: the frames, or cog_test_run's steps, begun so far
    COG_THREADSAFE double (*clock)(void);   // the loop's clock, in seconds: core_api->get_time, or the steps' time under cog_test_run
    cog_size (*window_reported_size)(void);   // the main thread's: the window's size as the system last reported it, not the snapshot's
    COG_THREADSAFE bool (*size_ok)(const char *call, cog_size size);   // whether both sides are above 0; if not, fails call
    // The main thread's: records an event, delivered with the system's in the order they were recorded: fn is called
    // with payload on the update's thread at the start of the next update, before the update callback.
    void (*event_record)(cog_event_fn fn, void *payload);
    // Path validation: why path, not NULL, names no file or mount, absolute or holding "..", or NULL where it may.
    COG_THREADSAFE const char *(*file_path_problem)(const char *path);
    COG_THREADSAFE bool (*file_path_ok)(const char *call, const char *path);   // fails call with the reason, or for NULL, where not
    // The system log's output: writes line, "LEVEL: message", to the system's own log, where it keeps one beside the
    // console: logcat in an Android app, in the console's place, which it returns true for; the unified log on iOS. False
    // where the console still gets the line, which core's default output then writes it to.
    COG_THREADSAFE bool (*log_write)(cog_log_level level, const char *line);
    // Whether call runs where the tests' calls may, in cog_test_run's body, outside callbacks and jobs; if not, fails
    // call. Checked by what a plugin gives tests, as audio's test_render.
    bool (*test_body_ok)(const char *call);

    // The loop: cog_run calls run, and cog_test_run test_run with its arguments, so the loop is the registered
    // platform's, and a plugin wrapping them sees each arrive. cog_run and cog_test_run call these; a game does not.
    void (*run)(void);
    int (*test_run)(const cog_test_desc *desc, cog_test_fn body, void *payload);
} cog_platform_api;

#define COG_PLATFORM_API         "cog.platform"
#define COG_PLATFORM_API_VERSION COG_VERSION_NUM(1, 1, 0)

static inline const cog_platform_api *cog_platform_api_get(void);   // the registered platform at this header's version, or NULL

// Calls the registered platform's run; without core or platform registered, ends the process saying why. If the engine
// cannot start or go on (no GPU device, no window), it logs the error and exits the process with code 1.
COG_API void cog_run(void);   // called once from the game's main(), after the composition; see architecture.md

// platform's plugin constructor, which cog_plugin_register_builtins registers under COG_PLATFORM_API, after core's: it
// replaces current with cog's platform. Requires core.
COG_API void *cog_platform_builtin_plugin(const void *current, uint32_t *out_version);

// platform's headless constructor, registered in the builtin's place: it replaces current with a platform that has no
// window system, for a server, a tool or a test with none. Its window is virtual, 1280×720 until set, and its frames
// render into gfx's offscreen target; its input is only what a test injects; its files and platform info are the
// machine's own. On desktop, under cog_run, SIGINT, SIGTERM and the Windows console's close do what a window's close
// button does: on_window_close's callback, or a quit. Each of cog_run's frames runs one update, so on the web a rate
// above the display's slows the game down; in single-thread mode a background budget above 0 bounds no frame. Requires
// core.
COG_API void *cog_platform_headless_plugin(const void *current, uint32_t *out_version);

static inline const cog_platform_api *cog_platform_api_get(void) {
    return (const cog_platform_api *)cog_plugin_get(COG_PLATFORM_API, COG_PLATFORM_API_VERSION);
}

#ifdef __cplusplus
}
#endif

#endif // COG_PUBLIC_PLATFORM_H
