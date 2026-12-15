// Android's touches and keys, from the activity's input queue, read on cog's thread (platform.h's Android's input;
// architecture.md, Input and Platform code), after the Go engine's input thread and key reading.
//
// The UI thread's onInputQueueCreated hands the queue over, and cog's thread attaches it to its own looper as it next
// reads, so its waits for the choreographer wake for input too; onInputQueueDestroyed detaches it under the same lock,
// so cog's thread never reads a queue Android has taken back. Each event goes to the IME first, then is read and
// finished: handled for what cog reports, unhandled for the rest. A pad's joystick motions and buttons go to
// gamepads.c.
//
// Pointers are touches by their pointer id, which the shared input turns into a fresh touch id at each down. Keys are
// placed by their scan code, Linux's evdev code, else by their key code at its US place. Their labels and the text
// they type come from KeyCharacterMap through JNI, on cog's thread, which run.c keeps attached to the VM: the labels
// from the map of the last full keyboard a key went down on, the virtual keyboard's before any, through the key code
// the layout gives each place from API 33 (InputDevice.getKeyCodeForKeyLocation) and the US one before. They are read
// as the first queue is read, again at a configuration change, as a keyboard comes or goes, and when a key goes down
// on another full keyboard or on one whose map changed.

#include "platform/platform.h"
#include "cog.h"

#include <android/input.h>
#include <android/keycodes.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <jni.h>
#include <pthread.h>

// ---- Keys

// The key code of each key's US place, as Android's Generic.kl gives its evdev code: 0 for a key with none. Backspace
// is KEYCODE_DEL and Delete KEYCODE_FORWARD_DEL, Home and End KEYCODE_MOVE_HOME and KEYCODE_MOVE_END, the arrows the
// D-pad's, Print Screen KEYCODE_SYSRQ, Pause KEYCODE_BREAK and Menu KEYCODE_MENU.
static const int32_t us_key_codes[COG_KEY_COUNT] = {
    [COG_KEY_A] = AKEYCODE_A, [COG_KEY_B] = AKEYCODE_B, [COG_KEY_C] = AKEYCODE_C, [COG_KEY_D] = AKEYCODE_D,
    [COG_KEY_E] = AKEYCODE_E, [COG_KEY_F] = AKEYCODE_F, [COG_KEY_G] = AKEYCODE_G, [COG_KEY_H] = AKEYCODE_H,
    [COG_KEY_I] = AKEYCODE_I, [COG_KEY_J] = AKEYCODE_J, [COG_KEY_K] = AKEYCODE_K, [COG_KEY_L] = AKEYCODE_L,
    [COG_KEY_M] = AKEYCODE_M, [COG_KEY_N] = AKEYCODE_N, [COG_KEY_O] = AKEYCODE_O, [COG_KEY_P] = AKEYCODE_P,
    [COG_KEY_Q] = AKEYCODE_Q, [COG_KEY_R] = AKEYCODE_R, [COG_KEY_S] = AKEYCODE_S, [COG_KEY_T] = AKEYCODE_T,
    [COG_KEY_U] = AKEYCODE_U, [COG_KEY_V] = AKEYCODE_V, [COG_KEY_W] = AKEYCODE_W, [COG_KEY_X] = AKEYCODE_X,
    [COG_KEY_Y] = AKEYCODE_Y, [COG_KEY_Z] = AKEYCODE_Z,
    [COG_KEY_0] = AKEYCODE_0, [COG_KEY_1] = AKEYCODE_1, [COG_KEY_2] = AKEYCODE_2, [COG_KEY_3] = AKEYCODE_3,
    [COG_KEY_4] = AKEYCODE_4, [COG_KEY_5] = AKEYCODE_5, [COG_KEY_6] = AKEYCODE_6, [COG_KEY_7] = AKEYCODE_7,
    [COG_KEY_8] = AKEYCODE_8, [COG_KEY_9] = AKEYCODE_9,
    [COG_KEY_F1] = AKEYCODE_F1, [COG_KEY_F2] = AKEYCODE_F2, [COG_KEY_F3] = AKEYCODE_F3, [COG_KEY_F4] = AKEYCODE_F4,
    [COG_KEY_F5] = AKEYCODE_F5, [COG_KEY_F6] = AKEYCODE_F6, [COG_KEY_F7] = AKEYCODE_F7, [COG_KEY_F8] = AKEYCODE_F8,
    [COG_KEY_F9] = AKEYCODE_F9, [COG_KEY_F10] = AKEYCODE_F10, [COG_KEY_F11] = AKEYCODE_F11,
    [COG_KEY_F12] = AKEYCODE_F12,
    [COG_KEY_ESCAPE] = AKEYCODE_ESCAPE, [COG_KEY_ENTER] = AKEYCODE_ENTER, [COG_KEY_TAB] = AKEYCODE_TAB,
    [COG_KEY_BACKSPACE] = AKEYCODE_DEL, [COG_KEY_SPACE] = AKEYCODE_SPACE,
    [COG_KEY_INSERT] = AKEYCODE_INSERT, [COG_KEY_DELETE] = AKEYCODE_FORWARD_DEL, [COG_KEY_HOME] = AKEYCODE_MOVE_HOME,
    [COG_KEY_END] = AKEYCODE_MOVE_END, [COG_KEY_PAGE_UP] = AKEYCODE_PAGE_UP, [COG_KEY_PAGE_DOWN] = AKEYCODE_PAGE_DOWN,
    [COG_KEY_LEFT] = AKEYCODE_DPAD_LEFT, [COG_KEY_RIGHT] = AKEYCODE_DPAD_RIGHT, [COG_KEY_UP] = AKEYCODE_DPAD_UP,
    [COG_KEY_DOWN] = AKEYCODE_DPAD_DOWN,
    [COG_KEY_GRAVE] = AKEYCODE_GRAVE, [COG_KEY_MINUS] = AKEYCODE_MINUS, [COG_KEY_EQUAL] = AKEYCODE_EQUALS,
    [COG_KEY_LEFT_BRACKET] = AKEYCODE_LEFT_BRACKET, [COG_KEY_RIGHT_BRACKET] = AKEYCODE_RIGHT_BRACKET,
    [COG_KEY_BACKSLASH] = AKEYCODE_BACKSLASH, [COG_KEY_SEMICOLON] = AKEYCODE_SEMICOLON,
    [COG_KEY_APOSTROPHE] = AKEYCODE_APOSTROPHE, [COG_KEY_COMMA] = AKEYCODE_COMMA, [COG_KEY_PERIOD] = AKEYCODE_PERIOD,
    [COG_KEY_SLASH] = AKEYCODE_SLASH,
    [COG_KEY_LEFT_SHIFT] = AKEYCODE_SHIFT_LEFT, [COG_KEY_RIGHT_SHIFT] = AKEYCODE_SHIFT_RIGHT,
    [COG_KEY_LEFT_CTRL] = AKEYCODE_CTRL_LEFT, [COG_KEY_RIGHT_CTRL] = AKEYCODE_CTRL_RIGHT,
    [COG_KEY_LEFT_ALT] = AKEYCODE_ALT_LEFT, [COG_KEY_RIGHT_ALT] = AKEYCODE_ALT_RIGHT,
    [COG_KEY_LEFT_SUPER] = AKEYCODE_META_LEFT, [COG_KEY_RIGHT_SUPER] = AKEYCODE_META_RIGHT,
    [COG_KEY_MENU] = AKEYCODE_MENU,
    [COG_KEY_CAPS_LOCK] = AKEYCODE_CAPS_LOCK, [COG_KEY_NUM_LOCK] = AKEYCODE_NUM_LOCK,
    [COG_KEY_SCROLL_LOCK] = AKEYCODE_SCROLL_LOCK, [COG_KEY_PRINT_SCREEN] = AKEYCODE_SYSRQ,
    [COG_KEY_PAUSE] = AKEYCODE_BREAK,
    [COG_KEY_KP_0] = AKEYCODE_NUMPAD_0, [COG_KEY_KP_1] = AKEYCODE_NUMPAD_1, [COG_KEY_KP_2] = AKEYCODE_NUMPAD_2,
    [COG_KEY_KP_3] = AKEYCODE_NUMPAD_3, [COG_KEY_KP_4] = AKEYCODE_NUMPAD_4, [COG_KEY_KP_5] = AKEYCODE_NUMPAD_5,
    [COG_KEY_KP_6] = AKEYCODE_NUMPAD_6, [COG_KEY_KP_7] = AKEYCODE_NUMPAD_7, [COG_KEY_KP_8] = AKEYCODE_NUMPAD_8,
    [COG_KEY_KP_9] = AKEYCODE_NUMPAD_9,
    [COG_KEY_KP_DECIMAL] = AKEYCODE_NUMPAD_DOT, [COG_KEY_KP_DIVIDE] = AKEYCODE_NUMPAD_DIVIDE,
    [COG_KEY_KP_MULTIPLY] = AKEYCODE_NUMPAD_MULTIPLY, [COG_KEY_KP_SUBTRACT] = AKEYCODE_NUMPAD_SUBTRACT,
    [COG_KEY_KP_ADD] = AKEYCODE_NUMPAD_ADD, [COG_KEY_KP_ENTER] = AKEYCODE_NUMPAD_ENTER,
};

cog_key cog_android_key_of_event(int32_t scan_code, int32_t key_code) {
    if (scan_code > 0) {
        cog_key key = cog_linux_key_of_evdev_code((uint32_t)scan_code);
        if (key != COG_KEY_UNKNOWN) return key;
    }
    if (key_code > 0)
        for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++)
            if (us_key_codes[key] == key_code) return (cog_key)key;
    return COG_KEY_UNKNOWN;
}

// KeyCharacterMap's values cog reads its maps with.
constexpr int32_t virtual_keyboard_id = -1;           // VIRTUAL_KEYBOARD, the device adb's input keyevent types on
constexpr int32_t full_keyboard_type = 4;             // FULL, a full PC-style keyboard's type
constexpr uint32_t combining_accent = 0x80000000;     // COMBINING_ACCENT, set on a dead key's character
constexpr uint32_t combining_accent_mask = 0x7fffffff; // COMBINING_ACCENT_MASK, which masks the accent out

// What cog's thread calls through JNI, looked up at its first call: global references to the classes, and their
// methods, key_code_for_location NULL below API 33.
static struct {
    bool looked_up, usable;
    jclass character_map_class, input_device_class, character_class;
    jmethodID load, get, get_keyboard_type, get_dead_char, get_device, key_code_for_location, to_upper_case;
} java;

// The VM, the first activity's: NULL in a plain executable.
static JavaVM *java_vm;

// Clears the exception pending, if any: whether there was one.
static bool clear_exception(JNIEnv *env) {
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionClear(env);
    return true;
}

// A global reference to the class of name, a system class, which cog's thread finds: NULL where it cannot.
static jclass find_class(JNIEnv *env, const char *name) {
    jclass local = (*env)->FindClass(env, name);
    if (clear_exception(env) || !local) return nullptr;
    jclass global = (*env)->NewGlobalRef(env, local);
    (*env)->DeleteLocalRef(env, local);
    return global;
}

static bool look_up_java(JNIEnv *env) {
    java.character_map_class = find_class(env, "android/view/KeyCharacterMap");
    java.input_device_class = find_class(env, "android/view/InputDevice");
    java.character_class = find_class(env, "java/lang/Character");
    if (!java.character_map_class || !java.input_device_class || !java.character_class) return false;
    jclass map = java.character_map_class;
    java.load = (*env)->GetStaticMethodID(env, map, "load", "(I)Landroid/view/KeyCharacterMap;");
    java.get = (*env)->GetMethodID(env, map, "get", "(II)I");
    java.get_keyboard_type = (*env)->GetMethodID(env, map, "getKeyboardType", "()I");
    java.get_dead_char = (*env)->GetStaticMethodID(env, map, "getDeadChar", "(II)I");
    java.get_device = (*env)->GetStaticMethodID(env, java.input_device_class, "getDevice",
                                                "(I)Landroid/view/InputDevice;");
    java.to_upper_case = (*env)->GetStaticMethodID(env, java.character_class, "toUpperCase", "(I)I");
    if (clear_exception(env) || !java.load || !java.get || !java.get_keyboard_type || !java.get_dead_char ||
        !java.get_device || !java.to_upper_case)
        return false;
    java.key_code_for_location = (*env)->GetMethodID(env, java.input_device_class, "getKeyCodeForKeyLocation", "(I)I");
    if (clear_exception(env)) java.key_code_for_location = nullptr;
    return true;
}

JNIEnv *cog_android_main_thread_env(void) {
    JNIEnv *env;
    if (!java_vm || (*java_vm)->GetEnv(java_vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) return nullptr;
    return env;
}

// cog's thread's environment, the JNI calls looked up: NULL in a plain executable, or where they cannot be, which is
// logged once.
static JNIEnv *java_env(void) {
    JNIEnv *env = cog_android_main_thread_env();
    if (!env) return nullptr;
    if (!java.looked_up) {
        java.looked_up = true;
        java.usable = look_up_java(env);
        if (!java.usable)
            cog_log(COG_LOG_WARN, "Android: KeyCharacterMap cannot be reached through JNI, so keys show their US labels "
                                  "and type no text");
    }
    return java.usable ? env : nullptr;
}

// A keyboard's character map as last loaded: the device's id and a global reference to its KeyCharacterMap, NULL
// before any.
typedef struct character_map {
    int32_t device_id;
    jobject map;
} character_map;

// cog's thread's keyboard.
static struct {
    character_map event_map; // the map of the device of the last key down
    character_map label_map; // the last full keyboard's a key went down on, the virtual keyboard's before any
    bool typing;             // whether keys type text: while text input is on
    uint32_t pending_accent; // the accent of the dead key typed last while typing, 0 for none
} keyboard = {.label_map.device_id = virtual_keyboard_id};

// Set as an activity is made, as a configuration changes and at first, for cog's thread to load the labels' map again.
static bool labels_stale = true; // read and written atomically

// Loads into loaded the character map device_id has now, Android's virtual keyboard's for a device gone, and gives
// whether it is another device's or another map than loaded held. Where it cannot be loaded, loaded stays.
static bool load_character_map(JNIEnv *env, character_map *loaded, int32_t device_id) {
    jobject map = (*env)->CallStaticObjectMethod(env, java.character_map_class, java.load, device_id);
    if (clear_exception(env) || !map) return false;
    bool changed = loaded->device_id != device_id || !loaded->map || !(*env)->IsSameObject(env, loaded->map, map);
    if (changed) {
        if (loaded->map) (*env)->DeleteGlobalRef(env, loaded->map);
        loaded->device_id = device_id;
        loaded->map = (*env)->NewGlobalRef(env, map);
    }
    (*env)->DeleteLocalRef(env, map);
    return changed;
}

// The character map types for key_code with meta_state, a dead key's accent with combining_accent set: 0 for none.
static uint32_t read_character(JNIEnv *env, const character_map *loaded, int32_t key_code, int32_t meta_state) {
    jint character = (*env)->CallIntMethod(env, loaded->map, java.get, key_code, meta_state);
    return clear_exception(env) ? 0 : (uint32_t)character;
}

// Writes code point as UTF-8 into text, terminated: nothing for one past Unicode or a surrogate.
static void encode_utf8(uint32_t code_point, char text[5]) {
    if (code_point < 0x80) {
        text[0] = (char)code_point;
        text[1] = 0;
    } else if (code_point < 0x800) {
        text[0] = (char)(0xc0 | code_point >> 6);
        text[1] = (char)(0x80 | (code_point & 0x3f));
        text[2] = 0;
    } else if (code_point < 0x10000 && (code_point < 0xd800 || code_point > 0xdfff)) {
        text[0] = (char)(0xe0 | code_point >> 12);
        text[1] = (char)(0x80 | (code_point >> 6 & 0x3f));
        text[2] = (char)(0x80 | (code_point & 0x3f));
        text[3] = 0;
    } else if (code_point >= 0x10000 && code_point < 0x110000) {
        text[0] = (char)(0xf0 | code_point >> 18);
        text[1] = (char)(0x80 | (code_point >> 12 & 0x3f));
        text[2] = (char)(0x80 | (code_point >> 6 & 0x3f));
        text[3] = (char)(0x80 | (code_point & 0x3f));
        text[4] = 0;
    } else {
        text[0] = 0;
    }
}

// Reads every key's label from the labels' map, through the key code its device's layout gives the key's place, or
// its US key code below API 33 or where the layout gives none: what that types with no modifier, a dead key its
// accent, upper-cased.
static void read_labels(JNIEnv *env) {
    (*env)->PushLocalFrame(env, 4);
    jobject device = nullptr;
    if (java.key_code_for_location) {
        device = (*env)->CallStaticObjectMethod(env, java.input_device_class, java.get_device,
                                                keyboard.label_map.device_id);
        if (clear_exception(env)) device = nullptr;
    }
    cog_key_label labels[COG_KEY_COUNT] = {};
    for (int key = COG_KEY_A; key < COG_KEY_COUNT; key++) {
        int32_t key_code = us_key_codes[key];
        if (!key_code) continue;
        if (device) {
            jint layout_key_code = (*env)->CallIntMethod(env, device, java.key_code_for_location, key_code);
            if (!clear_exception(env) && layout_key_code > 0) key_code = layout_key_code;
        }
        uint32_t character = read_character(env, &keyboard.label_map, key_code, 0) & combining_accent_mask;
        if (!character) continue;
        jint upper = (*env)->CallStaticIntMethod(env, java.character_class, java.to_upper_case, (jint)character);
        if (!clear_exception(env)) character = (uint32_t)upper;
        encode_utf8(character, labels[key]);
    }
    (*env)->PopLocalFrame(env, nullptr);
    cog_input_labels(labels);
}

// Loads the labels' map again where a configuration changed, reading the labels anew where the map changed.
static void refresh_labels(void) {
    if (!__atomic_exchange_n(&labels_stale, false, __ATOMIC_ACQ_REL)) return;
    JNIEnv *env = java_env();
    if (env && load_character_map(env, &keyboard.label_map, keyboard.label_map.device_id)) read_labels(env);
}

// Loads the map of device_id, a key having gone down on it, and where it changed and is a full keyboard's, makes it
// the labels' map, reading the labels anew where that changed it.
static void follow_keyboard(JNIEnv *env, int32_t device_id) {
    if (!load_character_map(env, &keyboard.event_map, device_id) || device_id == virtual_keyboard_id) return;
    jint type = (*env)->CallIntMethod(env, keyboard.event_map.map, java.get_keyboard_type);
    if (clear_exception(env) || type != full_keyboard_type) return;
    if (load_character_map(env, &keyboard.label_map, device_id)) read_labels(env);
}

static void type_character(uint32_t character) {
    char text[5];
    encode_utf8(character, text);
    cog_input_text(text);
}

// Types what the key of event, going down or repeating, types in its device's map while typing, unless Ctrl or Meta
// is held: a dead key nothing until the next character, then the two combined, or each where they do not combine. A
// key typing no character, such as Shift, keeps the accent pending.
static void type_key(JNIEnv *env, const cog_android_key_event *event) {
    if (!keyboard.typing || !keyboard.event_map.map || event->meta_state & (AMETA_CTRL_ON | AMETA_META_ON)) return;
    uint32_t character = read_character(env, &keyboard.event_map, event->key_code, event->meta_state);
    if (!character) return;
    bool dead = character & combining_accent;
    character &= combining_accent_mask;
    uint32_t accent = keyboard.pending_accent;
    keyboard.pending_accent = 0;
    if (accent) {
        jint combined =
            (*env)->CallStaticIntMethod(env, java.character_map_class, java.get_dead_char, accent, character);
        if (!clear_exception(env) && combined) {
            type_character((uint32_t)combined);
            return;
        }
        type_character(accent);
    }
    if (dead)
        keyboard.pending_accent = character;
    else
        type_character(character);
}

void cog_android_set_key_typing(bool enabled) {
    keyboard.typing = enabled;
    if (!enabled) keyboard.pending_accent = 0;
}

void cog_android_back(bool) {}

bool cog_android_read_key(const cog_android_key_event *event) {
    bool down = event->action == AKEY_EVENT_ACTION_DOWN;
    if (!down && event->action != AKEY_EVENT_ACTION_UP) return false;
    if (event->key_code == AKEYCODE_BACK) {
        if (!down || event->repeat_count == 0) cog_android_back(down);
        return true;
    }
    cog_key key = cog_android_key_of_event(event->scan_code, event->key_code);
    if (key == COG_KEY_UNKNOWN) return false;
    if (!down) {
        cog_input_key(key, false);
        return true;
    }
    if (event->repeat_count > 0)
        cog_input_key_repeat(key);
    else
        cog_input_key(key, true);
    JNIEnv *env = java_env();
    if (env) {
        follow_keyboard(env, event->device_id);
        type_key(env, event);
    }
    return true;
}

// ---- Touches

// The pointer ids down, a bit each: Android's are below 32.
static uint32_t pointers_down;

static void lift_every_pointer(void) {
    for (uint32_t id = 0; id < 32; id++)
        if (pointers_down >> id & 1) cog_input_touch_up(id);
    pointers_down = 0;
}

void cog_android_read_motion(const cog_android_motion *motion) {
    uint32_t count = motion->pointer_count < cog_android_pointer_limit ? motion->pointer_count
                                                                        : cog_android_pointer_limit;
    uint32_t index = ((uint32_t)motion->action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                     AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    bool indexed = index < count && (uint32_t)motion->pointer_ids[index] < 32;
    uint32_t id = indexed ? (uint32_t)motion->pointer_ids[index] : 0;
    switch (motion->action & AMOTION_EVENT_ACTION_MASK) {
    case AMOTION_EVENT_ACTION_DOWN:
        // A gesture starts with no pointer down, so any left from one whose end never came is lifted.
        lift_every_pointer();
        [[fallthrough]];
    case AMOTION_EVENT_ACTION_POINTER_DOWN:
        if (!indexed) return;
        cog_input_touch_down(id, motion->pointer_positions[index]);
        pointers_down |= 1u << id;
        return;
    case AMOTION_EVENT_ACTION_MOVE:
        for (uint32_t i = 0; i < count; i++) {
            uint32_t moved = (uint32_t)motion->pointer_ids[i];
            if (moved < 32 && pointers_down >> moved & 1) cog_input_touch_move(moved, motion->pointer_positions[i]);
        }
        return;
    case AMOTION_EVENT_ACTION_UP:
    case AMOTION_EVENT_ACTION_POINTER_UP:
        if (!indexed || !(pointers_down >> id & 1)) return;
        cog_input_touch_move(id, motion->pointer_positions[index]);
        cog_input_touch_up(id);
        pointers_down &= ~(1u << id);
        return;
    case AMOTION_EVENT_ACTION_CANCEL: lift_every_pointer(); return;
    default: return; // hovers, scrolls and buttons
    }
}

// ---- The queue

// The activity's input queue. A pthread mutex guards it, since cog_mutex does nothing in single-thread mode, where the
// UI thread still runs beside cog's.
static struct {
    pthread_mutex_t lock;
    AInputQueue *given;    // under the lock: onInputQueueCreated's, NULL once destroyed
    AInputQueue *attached; // under the lock: the one attached to cog's thread's looper, detached as it is destroyed
    bool taken_back;       // under the lock: a queue was destroyed since cog's thread last read
} queue = {.lock = PTHREAD_MUTEX_INITIALIZER};

// Reads event, and gives whether cog reports it.
static bool read_event(const AInputEvent *event) {
    switch (AInputEvent_getType(event)) {
    case AINPUT_EVENT_TYPE_MOTION: {
        int32_t source = AInputEvent_getSource(event);
        if (source & AINPUT_SOURCE_CLASS_JOYSTICK) {
            cog_android_read_gamepad_motion(&(cog_android_gamepad_motion){
                .device_id = AInputEvent_getDeviceId(event),
                .x = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_X, 0),
                .y = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Y, 0),
                .z = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Z, 0),
                .rz = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RZ, 0),
                .left_trigger = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_LTRIGGER, 0),
                .right_trigger = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RTRIGGER, 0),
                .brake = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_BRAKE, 0),
                .gas = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_GAS, 0),
                .hat_x = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_X, 0),
                .hat_y = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_HAT_Y, 0),
            });
            return true;
        }
        if (!(source & AINPUT_SOURCE_CLASS_POINTER)) return false;
        cog_android_motion motion = {.action = AMotionEvent_getAction(event)};
        size_t count = AMotionEvent_getPointerCount(event);
        motion.pointer_count = count < cog_android_pointer_limit ? (uint32_t)count : cog_android_pointer_limit;
        for (uint32_t i = 0; i < motion.pointer_count; i++) {
            motion.pointer_ids[i] = AMotionEvent_getPointerId(event, i);
            motion.pointer_positions[i] = (cog_vec2){AMotionEvent_getX(event, i), AMotionEvent_getY(event, i)};
        }
        cog_android_read_motion(&motion);
        return true;
    }
    case AINPUT_EVENT_TYPE_KEY: {
        cog_android_key_event key = {
            .action = AKeyEvent_getAction(event),
            .key_code = AKeyEvent_getKeyCode(event),
            .scan_code = AKeyEvent_getScanCode(event),
            .meta_state = AKeyEvent_getMetaState(event),
            .repeat_count = AKeyEvent_getRepeatCount(event),
            .device_id = AInputEvent_getDeviceId(event),
        };
        if (cog_android_is_gamepad_source(AInputEvent_getSource(event)) && cog_android_read_gamepad_key(&key))
            return true;
        return cog_android_read_key(&key);
    }
    default: return false;
    }
}

// The looper's callback as input waits in the queue attached.
static int read_waiting_input(int, int, void *) {
    cog_android_read_input();
    return 1;
}

void cog_android_read_input(void) {
    refresh_labels();
    pthread_mutex_lock(&queue.lock);
    if (queue.taken_back) {
        queue.taken_back = false;
        lift_every_pointer();
    }
    if (queue.given && !queue.attached) {
        AInputQueue_attachLooper(queue.given, ALooper_forThread(), ALOOPER_POLL_CALLBACK, read_waiting_input,
                                 nullptr);
        queue.attached = queue.given;
    }
    AInputEvent *event;
    while (queue.attached && AInputQueue_getEvent(queue.attached, &event) >= 0) {
        // The IME takes what it wants first, and finishes it.
        if (AInputQueue_preDispatchEvent(queue.attached, event)) continue;
        AInputQueue_finishEvent(queue.attached, event, read_event(event));
    }
    pthread_mutex_unlock(&queue.lock);
}

// The UI thread's onInputQueueCreated: cog's thread attaches it as it next reads.
static void hand_queue_over(ANativeActivity *, AInputQueue *given) {
    pthread_mutex_lock(&queue.lock);
    queue.given = given;
    pthread_mutex_unlock(&queue.lock);
}

// The UI thread's onInputQueueDestroyed: Android frees the queue once it returns, so it is detached from cog's
// thread's looper first, under the lock cog's thread reads it under.
static void take_queue_back(ANativeActivity *, AInputQueue *destroyed) {
    pthread_mutex_lock(&queue.lock);
    if (queue.attached == destroyed) {
        AInputQueue_detachLooper(destroyed);
        queue.attached = nullptr;
    }
    if (queue.given == destroyed) queue.given = nullptr;
    queue.taken_back = true;
    pthread_mutex_unlock(&queue.lock);
}

// The UI thread's onConfigurationChanged, as a keyboard comes or goes.
static void mark_labels_stale(ANativeActivity *) {
    __atomic_store_n(&labels_stale, true, __ATOMIC_RELEASE);
}

void cog_android_input_created(ANativeActivity *activity) {
    // The same VM for every activity of the process, set by the first, before cog's thread starts.
    if (!java_vm) java_vm = activity->vm;
    activity->callbacks->onInputQueueCreated = hand_queue_over;
    activity->callbacks->onInputQueueDestroyed = take_queue_back;
    activity->callbacks->onConfigurationChanged = mark_labels_stale;
    mark_labels_stale(activity);
}
