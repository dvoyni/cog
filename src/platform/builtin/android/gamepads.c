// Android's gamepads, from the activity's input queue that input.c reads, handed to the shared slots through
// platform.h's backend interface (platform.h's Android's gamepads; architecture.md, Input), after SDL's Android
// joystick code.
//
// The NDK tells no device changes, and a listener is an interface JNI cannot implement, so cog's thread lists the
// input devices through JNI at each frame's step 1: InputDevice.getDeviceIds() answers from the list the system keeps
// current in the process, so a frame costs one call and a small array. Only a device not listed before is described.
// A device whose sources include the gamepad's or the joystick's is a pad: it takes the lowest free slot, named by its
// InputDevice's name, and a pad no longer listed frees its slot. A pad left out while four are connected joins as a
// slot frees.
//
// A pad's buttons come as key events, already mapped by Android's key layouts, and its sticks, triggers and hat as
// joystick motions, all finished as handled, so B never becomes Back. Rumble plays a one-shot VibrationEffect for the
// duration on the pad's vibrators: from API 31 its VibratorManager's first two, low-frequency on the first and high
// on the second, as SDL drives them, and on a single vibrator, as every pad has before API 31, the stronger strength.
// A motor at a strength rounding to no amplitude, or a rumble of no duration, cancels what plays. A pad without a
// vibrator has no motors. Vibrating needs the manifest's VIBRATE permission: without it, Android's refusal is logged
// once.
//
// Every local reference a JNI call makes is freed with its local frame, since cog's thread, attached for good, never
// returns to Java to free them.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <android/input.h>
#include <android/keycodes.h>
#include <jni.h>
#include <math.h>
#include <string.h>

bool cog_android_is_gamepad_source(int32_t sources) {
    return (sources & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD ||
           (sources & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
}

// ---- Through JNI

// What cog's thread calls through JNI, looked up at its first call: global references to the classes, and their
// methods, get_vibrator_manager NULL below API 31.
static struct {
    bool looked_up, usable;
    jclass input_device_class, vibrator_class, vibrator_manager_class, effect_class, string_class, security_exception;
    jmethodID get_device_ids, get_device, get_sources, get_name, get_vendor, get_product, get_vibrator;
    jmethodID get_vibrator_manager;
    jmethodID get_vibrator_ids, get_vibrator_by_id, has_vibrator, has_amplitude_control, vibrate, cancel;
    jmethodID create_one_shot, get_bytes;
} java;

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
    java.input_device_class = find_class(env, "android/view/InputDevice");
    java.vibrator_class = find_class(env, "android/os/Vibrator");
    java.effect_class = find_class(env, "android/os/VibrationEffect");
    java.string_class = find_class(env, "java/lang/String");
    java.security_exception = find_class(env, "java/lang/SecurityException");
    if (!java.input_device_class || !java.vibrator_class || !java.effect_class || !java.string_class ||
        !java.security_exception)
        return false;
    jclass device = java.input_device_class, vibrator = java.vibrator_class;
    java.get_device_ids = (*env)->GetStaticMethodID(env, device, "getDeviceIds", "()[I");
    java.get_device = (*env)->GetStaticMethodID(env, device, "getDevice", "(I)Landroid/view/InputDevice;");
    java.get_sources = (*env)->GetMethodID(env, device, "getSources", "()I");
    java.get_name = (*env)->GetMethodID(env, device, "getName", "()Ljava/lang/String;");
    java.get_vendor = (*env)->GetMethodID(env, device, "getVendorId", "()I");
    java.get_product = (*env)->GetMethodID(env, device, "getProductId", "()I");
    java.get_vibrator = (*env)->GetMethodID(env, device, "getVibrator", "()Landroid/os/Vibrator;");
    java.has_vibrator = (*env)->GetMethodID(env, vibrator, "hasVibrator", "()Z");
    java.has_amplitude_control = (*env)->GetMethodID(env, vibrator, "hasAmplitudeControl", "()Z");
    java.vibrate = (*env)->GetMethodID(env, vibrator, "vibrate", "(Landroid/os/VibrationEffect;)V");
    java.cancel = (*env)->GetMethodID(env, vibrator, "cancel", "()V");
    java.create_one_shot =
        (*env)->GetStaticMethodID(env, java.effect_class, "createOneShot", "(JI)Landroid/os/VibrationEffect;");
    java.get_bytes = (*env)->GetMethodID(env, java.string_class, "getBytes", "(Ljava/lang/String;)[B");
    if (clear_exception(env) || !java.get_device_ids || !java.get_device || !java.get_sources || !java.get_name ||
        !java.get_vendor || !java.get_product || !java.get_vibrator || !java.has_vibrator ||
        !java.has_amplitude_control || !java.vibrate || !java.cancel || !java.create_one_shot || !java.get_bytes)
        return false;
    // VibratorManager, from API 31.
    java.vibrator_manager_class = find_class(env, "android/os/VibratorManager");
    if (!java.vibrator_manager_class) return true;
    java.get_vibrator_manager =
        (*env)->GetMethodID(env, device, "getVibratorManager", "()Landroid/os/VibratorManager;");
    java.get_vibrator_ids = (*env)->GetMethodID(env, java.vibrator_manager_class, "getVibratorIds", "()[I");
    java.get_vibrator_by_id =
        (*env)->GetMethodID(env, java.vibrator_manager_class, "getVibrator", "(I)Landroid/os/Vibrator;");
    if (clear_exception(env) || !java.get_vibrator_ids || !java.get_vibrator_by_id) java.get_vibrator_manager = nullptr;
    return true;
}

// cog's thread's environment, the JNI calls looked up: NULL in a plain executable, or where they cannot be, which is
// logged once.
static JNIEnv *java_env(void) {
    JNIEnv *env = cog_android_main_thread_env();
    if (!env) return nullptr;
    if (!java.looked_up) {
        java.looked_up = true;
        java.usable = look_up_java(env);
        if (!java.usable) core_api->log(COG_LOG_WARN, "Android: InputDevice cannot be reached through JNI, so no gamepad "
                                                "connects");
    }
    return java.usable ? env : nullptr;
}

// Local references a call makes at most, freed with its frame.
constexpr jint local_reference_count = 8;

static uint32_t list_input_devices(int32_t *ids, uint32_t capacity) {
    JNIEnv *env = java_env();
    if (!env || (*env)->PushLocalFrame(env, local_reference_count) != JNI_OK) return 0;
    jintArray listed = (*env)->CallStaticObjectMethod(env, java.input_device_class, java.get_device_ids);
    uint32_t count = 0;
    if (!clear_exception(env) && listed) {
        count = (uint32_t)(*env)->GetArrayLength(env, listed);
        (*env)->GetIntArrayRegion(env, listed, 0, (jsize)(count < capacity ? count : capacity), ids);
    }
    (*env)->PopLocalFrame(env, nullptr);
    return count;
}

// The device of id, a local reference: NULL for one gone.
static jobject get_device(JNIEnv *env, int32_t id) {
    jobject device = (*env)->CallStaticObjectMethod(env, java.input_device_class, java.get_device, id);
    return clear_exception(env) ? nullptr : device;
}

// Writes string as UTF-8 into name, cut at a character's boundary to fit, terminated.
static void read_name(JNIEnv *env, jstring string, char name[128]) {
    name[0] = 0;
    jstring charset = (*env)->NewStringUTF(env, "UTF-8");
    jbyteArray bytes = charset ? (*env)->CallObjectMethod(env, string, java.get_bytes, charset) : nullptr;
    if (clear_exception(env) || !bytes) return;
    jsize length = (*env)->GetArrayLength(env, bytes);
    (*env)->GetByteArrayRegion(env, bytes, 0, length < 128 ? length : 128, (jbyte *)name);
    // Past 127 bytes, cut where a character starts.
    if (length > 127)
        for (length = 127; length > 0 && (name[length] & 0xC0) == 0x80; length--) {}
    name[length] = 0;
}

// The vibrator manager of device from API 31, a local reference: NULL below, or for none.
static jobject get_vibrator_manager(JNIEnv *env, jobject device) {
    if (!java.get_vibrator_manager) return nullptr;
    jobject manager = (*env)->CallObjectMethod(env, device, java.get_vibrator_manager);
    return clear_exception(env) ? nullptr : manager;
}

// The ids of manager's vibrators, a local reference: NULL for none.
static jintArray get_vibrator_ids(JNIEnv *env, jobject manager) {
    jintArray ids = (*env)->CallObjectMethod(env, manager, java.get_vibrator_ids);
    return clear_exception(env) ? nullptr : ids;
}

// How many vibrators device has: from API 31 its manager's, else 1 where its vibrator vibrates.
static uint32_t count_vibrators(JNIEnv *env, jobject device) {
    jobject manager = get_vibrator_manager(env, device);
    if (manager) {
        jintArray ids = get_vibrator_ids(env, manager);
        return ids ? (uint32_t)(*env)->GetArrayLength(env, ids) : 0;
    }
    jobject vibrator = (*env)->CallObjectMethod(env, device, java.get_vibrator);
    if (clear_exception(env) || !vibrator) return 0;
    jboolean has = (*env)->CallBooleanMethod(env, vibrator, java.has_vibrator);
    return !clear_exception(env) && has ? 1 : 0;
}

static bool describe_input_device(int32_t id, cog_android_input_device *described) {
    JNIEnv *env = java_env();
    if (!env || (*env)->PushLocalFrame(env, local_reference_count) != JNI_OK) return false;
    jobject device = get_device(env, id);
    if (device) {
        *described = (cog_android_input_device){.sources = (*env)->CallIntMethod(env, device, java.get_sources)};
        if (clear_exception(env)) described->sources = 0;
        // Only a pad's name, ids and vibrators are needed.
        if (cog_android_is_gamepad_source(described->sources)) {
            jstring name = (*env)->CallObjectMethod(env, device, java.get_name);
            if (!clear_exception(env) && name) read_name(env, name, described->name);
            described->vendor = (uint16_t)(*env)->CallIntMethod(env, device, java.get_vendor);
            if (clear_exception(env)) described->vendor = 0;
            described->product = (uint16_t)(*env)->CallIntMethod(env, device, java.get_product);
            if (clear_exception(env)) described->product = 0;
            described->vibrator_count = count_vibrators(env, device);
        }
    }
    (*env)->PopLocalFrame(env, nullptr);
    return device != nullptr;
}

// The device of id's vibrator at vibrator_index, a local reference: from API 31 its manager's, before its one vibrator; NULL
// for none.
static jobject get_vibrator(JNIEnv *env, int32_t id, uint32_t vibrator_index) {
    jobject device = get_device(env, id);
    if (!device) return nullptr;
    jobject manager = get_vibrator_manager(env, device);
    if (!manager) {
        jobject vibrator = (*env)->CallObjectMethod(env, device, java.get_vibrator);
        return clear_exception(env) || vibrator_index > 0 ? nullptr : vibrator;
    }
    jintArray ids = get_vibrator_ids(env, manager);
    if (!ids || vibrator_index >= (uint32_t)(*env)->GetArrayLength(env, ids)) return nullptr;
    jint vibrator_id;
    (*env)->GetIntArrayRegion(env, ids, (jsize)vibrator_index, 1, &vibrator_id);
    jobject vibrator = (*env)->CallObjectMethod(env, manager, java.get_vibrator_by_id, vibrator_id);
    return clear_exception(env) ? nullptr : vibrator;
}

// Whether Android refused a rumble, since the manifest asks no VIBRATE permission: logged once.
static bool rumble_refused;

// Logs the exception a vibration left pending: Android's refusal once, anything else each time.
static void report_vibration_exception(JNIEnv *env) {
    jthrowable thrown = (*env)->ExceptionOccurred(env);
    (*env)->ExceptionClear(env);
    if (!(*env)->IsInstanceOf(env, thrown, java.security_exception)) {
        core_api->fail_later("platform_api->gamepad_rumble: Android could not vibrate the pad");
    } else if (!rumble_refused) {
        rumble_refused = true;
        core_api->fail_later("platform_api->gamepad_rumble: Android refuses to vibrate the pad, since the app's manifest asks no "
                       "android.permission.VIBRATE");
    }
}

// Vibrator.DEFAULT_AMPLITUDE, for a vibrator that controls no amplitude.
constexpr jint default_amplitude = -1;

static void vibrate_input_device(int32_t id, uint32_t vibrator_index, int64_t milliseconds, int32_t amplitude) {
    JNIEnv *env = java_env();
    if (!env || (*env)->PushLocalFrame(env, local_reference_count) != JNI_OK) return;
    jobject vibrator = get_vibrator(env, id, vibrator_index);
    if (vibrator && !milliseconds) {
        (*env)->CallVoidMethod(env, vibrator, java.cancel);
    } else if (vibrator) {
        jboolean controls_amplitude = (*env)->CallBooleanMethod(env, vibrator, java.has_amplitude_control);
        jobject effect = nullptr;
        if (!(*env)->ExceptionCheck(env))
            effect = (*env)->CallStaticObjectMethod(env, java.effect_class, java.create_one_shot, (jlong)milliseconds,
                                                    controls_amplitude ? amplitude : default_amplitude);
        if (effect && !(*env)->ExceptionCheck(env)) (*env)->CallVoidMethod(env, vibrator, java.vibrate, effect);
    }
    if ((*env)->ExceptionCheck(env)) report_vibration_exception(env);
    (*env)->PopLocalFrame(env, nullptr);
}

uint32_t (*cog_android_list_input_devices)(int32_t *ids, uint32_t capacity) = list_input_devices;
bool (*cog_android_describe_input_device)(int32_t id, cog_android_input_device *device) = describe_input_device;
void (*cog_android_vibrate_input_device)(int32_t id, uint32_t vibrator_index, int64_t milliseconds,
                                         int32_t amplitude) = vibrate_input_device;

// ---- Pads

// The input devices one poll reads, at most: those past it are left unread.
constexpr uint32_t most_devices = 64;

// The pads known at once, at most: those past it are left out.
constexpr uint32_t most_pads = 16;

// The d-pad's directions, in cog_gamepad_button's order from COG_GAMEPAD_DPAD_UP.
enum { HAT_UP, HAT_DOWN, HAT_LEFT, HAT_RIGHT, HAT_DIRECTION_COUNT };

// A pad listed and not yet gone, in a place of its own until then, which its slot's backend points at.
typedef struct android_pad {
    bool holds_pad; // the place holds a pad
    int32_t device_id;
    uint32_t slot; // COG_GAMEPAD_COUNT while left out
    cog_android_input_device device;
    bool hat_directions[HAT_DIRECTION_COUNT]; // the directions its hat holds
} android_pad;

// cog's thread's.
static struct {
    bool started;
    uint32_t listed_count; // the devices the last poll listed
    int32_t listed_ids[most_devices];
    android_pad pads[most_pads];
} gamepads;

static bool holds_id(const int32_t *ids, uint32_t count, int32_t id) {
    for (uint32_t i = 0; i < count; i++)
        if (ids[i] == id) return true;
    return false;
}

// The pad of device_id, NULL for none.
static android_pad *find_pad(int32_t device_id) {
    for (uint32_t i = 0; i < most_pads; i++)
        if (gamepads.pads[i].holds_pad && gamepads.pads[i].device_id == device_id) return &gamepads.pads[i];
    return nullptr;
}

// Plays strength on the pad's vibrator at vibrator_index for milliseconds, or stops it where either rounds to nothing.
static void play(const android_pad *pad, uint32_t vibrator_index, float strength, int64_t milliseconds) {
    int32_t amplitude = (int32_t)lroundf(strength * 255);
    cog_android_vibrate_input_device(pad->device_id, vibrator_index, amplitude ? milliseconds : 0, amplitude);
}

// The slot's backend rumble, for a pad with a vibrator.
static void rumble(void *device, float low, float high, float seconds) {
    const android_pad *pad = device;
    double rounded = round((double)seconds * 1000);
    // Some 35 years stand for any longer.
    int64_t milliseconds = rounded < 1 ? 0 : (int64_t)fmin(rounded, 0x1p40);
    if (pad->device.vibrator_count >= 2) {
        play(pad, 0, low, milliseconds);
        play(pad, 1, high, milliseconds);
    } else {
        play(pad, 0, fmaxf(low, high), milliseconds);
    }
}

// Gives pad the lowest free slot, if one is free.
static void connect_pad(android_pad *pad) {
    const cog_android_input_device *device = &pad->device;
    pad->slot = cog_input_gamepad_connect(
        device->name, cog_gamepad_find_family(device->vendor, device->product, device->name),
        device->vibrator_count ? rumble : nullptr, pad);
}

static void disconnect_pad(android_pad *pad) {
    if (pad->slot < COG_GAMEPAD_COUNT) cog_input_gamepad_disconnect(pad->slot);
    *pad = (android_pad){};
}

// Takes device_id as a pad where it is one and a place is free: left out until connect_pad.
static android_pad *take_pad(int32_t device_id) {
    cog_android_input_device device;
    if (!cog_android_describe_input_device(device_id, &device) || !cog_android_is_gamepad_source(device.sources))
        return nullptr;
    for (uint32_t i = 0; i < most_pads; i++) {
        android_pad *place = &gamepads.pads[i];
        if (place->holds_pad) continue;
        *place = (android_pad){.holds_pad = true, .device_id = device_id, .slot = COG_GAMEPAD_COUNT, .device = device};
        return place;
    }
    return nullptr;
}

void cog_android_poll_gamepads(void) {
    if (!gamepads.started) return;
    int32_t ids[most_devices];
    uint32_t count = cog_android_list_input_devices(ids, most_devices);
    if (count > most_devices) count = most_devices;
    // Those gone first, freeing their slots for those left out, which have waited longest, then the new ones in the
    // order Android lists them.
    for (uint32_t i = 0; i < most_pads; i++) {
        android_pad *pad = &gamepads.pads[i];
        if (pad->holds_pad && !holds_id(ids, count, pad->device_id)) disconnect_pad(pad);
    }
    for (uint32_t i = 0; i < most_pads; i++) {
        android_pad *pad = &gamepads.pads[i];
        if (pad->holds_pad && pad->slot == COG_GAMEPAD_COUNT) connect_pad(pad);
    }
    for (uint32_t i = 0; i < count; i++) {
        if (holds_id(gamepads.listed_ids, gamepads.listed_count, ids[i])) continue;
        android_pad *pad = take_pad(ids[i]);
        if (pad) connect_pad(pad);
    }
    memcpy(gamepads.listed_ids, ids, count * sizeof ids[0]);
    gamepads.listed_count = count;
}

void cog_android_gamepads_start(void) {
    gamepads.started = true;
}

// Disconnects every pad, in their slots' order, and forgets those left out.
void cog_android_gamepads_stop(void) {
    for (uint32_t slot = 0; slot < COG_GAMEPAD_COUNT; slot++)
        for (uint32_t i = 0; i < most_pads; i++)
            if (gamepads.pads[i].holds_pad && gamepads.pads[i].slot == slot) disconnect_pad(&gamepads.pads[i]);
    gamepads = (typeof(gamepads)){};
}

// ---- Buttons and axes

cog_gamepad_button cog_android_gamepad_button_of_key_code(int32_t key_code) {
    switch (key_code) {
    case AKEYCODE_BUTTON_A:
    case AKEYCODE_DPAD_CENTER: return COG_GAMEPAD_SOUTH;
    case AKEYCODE_BUTTON_B: return COG_GAMEPAD_EAST;
    case AKEYCODE_BUTTON_X: return COG_GAMEPAD_WEST;
    case AKEYCODE_BUTTON_Y: return COG_GAMEPAD_NORTH;
    case AKEYCODE_BUTTON_L1: return COG_GAMEPAD_LEFT_SHOULDER;
    case AKEYCODE_BUTTON_R1: return COG_GAMEPAD_RIGHT_SHOULDER;
    case AKEYCODE_BUTTON_THUMBL: return COG_GAMEPAD_LEFT_STICK;
    case AKEYCODE_BUTTON_THUMBR: return COG_GAMEPAD_RIGHT_STICK;
    case AKEYCODE_BUTTON_SELECT:
    case AKEYCODE_BACK: return COG_GAMEPAD_BACK;
    case AKEYCODE_BUTTON_START:
    case AKEYCODE_MENU: return COG_GAMEPAD_START;
    case AKEYCODE_BUTTON_MODE: return COG_GAMEPAD_GUIDE;
    case AKEYCODE_DPAD_UP: return COG_GAMEPAD_DPAD_UP;
    case AKEYCODE_DPAD_DOWN: return COG_GAMEPAD_DPAD_DOWN;
    case AKEYCODE_DPAD_LEFT: return COG_GAMEPAD_DPAD_LEFT;
    case AKEYCODE_DPAD_RIGHT: return COG_GAMEPAD_DPAD_RIGHT;
    default: return COG_GAMEPAD_BUTTON_COUNT;
    }
}

// Whether key_code is one of Android's gamepad buttons, as KeyEvent.isGamepadButton tells.
static bool is_gamepad_button(int32_t key_code) {
    return (key_code >= AKEYCODE_BUTTON_A && key_code <= AKEYCODE_BUTTON_MODE) ||
           (key_code >= AKEYCODE_BUTTON_1 && key_code <= AKEYCODE_BUTTON_16);
}

bool cog_android_read_gamepad_key(const cog_android_key_event *event) {
    bool down = event->action == AKEY_EVENT_ACTION_DOWN;
    if (!down && event->action != AKEY_EVENT_ACTION_UP) return false;
    cog_gamepad_button button = cog_android_gamepad_button_of_key_code(event->key_code);
    if (button == COG_GAMEPAD_BUTTON_COUNT) return is_gamepad_button(event->key_code);
    const android_pad *pad = find_pad(event->device_id);
    if (pad && pad->slot < COG_GAMEPAD_COUNT && !(down && event->repeat_count > 0))
        cog_input_gamepad_button(pad->slot, button, down);
    return true;
}

void cog_android_read_gamepad_motion(const cog_android_gamepad_motion *motion) {
    android_pad *pad = find_pad(motion->device_id);
    if (!pad || pad->slot == COG_GAMEPAD_COUNT) return;
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_LEFT_X, motion->x);
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_LEFT_Y, motion->y);
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_RIGHT_X, motion->z);
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_RIGHT_Y, motion->rz);
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_LEFT_TRIGGER, fmaxf(motion->left_trigger, motion->brake));
    cog_input_gamepad_axis(pad->slot, COG_GAMEPAD_RIGHT_TRIGGER, fmaxf(motion->right_trigger, motion->gas));
    bool directions[HAT_DIRECTION_COUNT] = {
        [HAT_UP] = motion->hat_y < -0.5f,
        [HAT_DOWN] = motion->hat_y > 0.5f,
        [HAT_LEFT] = motion->hat_x < -0.5f,
        [HAT_RIGHT] = motion->hat_x > 0.5f,
    };
    for (uint32_t i = 0; i < HAT_DIRECTION_COUNT; i++) {
        if (directions[i] == pad->hat_directions[i]) continue;
        pad->hat_directions[i] = directions[i];
        cog_input_gamepad_button(pad->slot, (cog_gamepad_button)(COG_GAMEPAD_DPAD_UP + i), directions[i]);
    }
}
