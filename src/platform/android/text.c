// Typed text on Android, through CogActivity's hidden field (architecture.md, Input and Platform code; api.md, Input).
//
// Text input turned on, off or to another kind, as the window applies it at the next frame, asks the activity alive to
// follow it: its followTextInput posts to the UI thread, where the field reads the kind's InputType through
// textInputType, 0 while text input is off, and shows or hides the keyboard if that differs from what the field does,
// or takes the type and restarts the keyboard's input where only the kind changed. So the last post to run follows the
// last change whatever the order the posts came in, and an activity Android makes again follows it as it is made, even
// after a change made while no activity lived. Without CogActivity no call is made, and nothing is shown or logged.
//
// The field's watcher, on the UI thread, hands C each edit of its committed text: the code points deleted from the end
// of what C last saw, then the UTF-8 inserted. C records them, and the action key, under its own lock for the next
// frame, whose step 1 hands them to input: a Backspace pressed and released for each code point deleted, the text
// typed in the order it came, and Enter for the action key. The lock is a pthread mutex, since the UI thread runs
// beside cog's thread in single-thread mode too.

#include "core/core.h"
#include "platform/platform.h"
#include "cog.h"

#include <pthread.h>
#include <string.h>

// What the field recorded since the last take.
typedef struct text_edits {
    uint32_t backspaces;
    uint32_t action_keys;
    char *text; // UTF-8, terminated once anything was typed; from cog_alloc
    size_t length, capacity;
} text_edits;

static struct {
    pthread_mutex_t lock;
    text_edits recorded; // under the lock
    text_edits taken;    // the main thread's: the buffer the last take swapped out, reused by the next
} edits = {.lock = PTHREAD_MUTEX_INITIALIZER};

// The field's InputType while text input is on, 0 while it is off: written by the main thread, read by the UI thread.
static _Atomic int32_t text_input_type;

// android.text.InputType's flags, as Android names them.
enum {
    TYPE_CLASS_TEXT = 0x1,
    TYPE_CLASS_NUMBER = 0x2,
    TYPE_NUMBER_FLAG_DECIMAL = 0x2000,
    TYPE_TEXT_VARIATION_URI = 0x10,
    TYPE_TEXT_VARIATION_EMAIL_ADDRESS = 0x20,
    TYPE_TEXT_VARIATION_PASSWORD = 0x80,
    TYPE_TEXT_FLAG_NO_SUGGESTIONS = 0x80000,
};

// Each kind's InputType. Text has no suggestions, so a Latin keyboard commits each letter as it is typed, and neither
// has a password, which the keyboard so never learns.
static const int32_t input_types[] = {
    [COG_TEXT_INPUT_OFF] = 0,
    [COG_TEXT_INPUT_TEXT] = TYPE_CLASS_TEXT | TYPE_TEXT_FLAG_NO_SUGGESTIONS,
    [COG_TEXT_INPUT_NUMBER] = TYPE_CLASS_NUMBER,
    [COG_TEXT_INPUT_DECIMAL] = TYPE_CLASS_NUMBER | TYPE_NUMBER_FLAG_DECIMAL,
    [COG_TEXT_INPUT_EMAIL] = TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_EMAIL_ADDRESS | TYPE_TEXT_FLAG_NO_SUGGESTIONS,
    [COG_TEXT_INPUT_URL] = TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_URI | TYPE_TEXT_FLAG_NO_SUGGESTIONS,
    [COG_TEXT_INPUT_PASSWORD] = TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_PASSWORD | TYPE_TEXT_FLAG_NO_SUGGESTIONS,
};

void cog_android_record_text_edit(uint32_t deleted, const char *inserted, size_t length) {
    pthread_mutex_lock(&edits.lock);
    text_edits *at = &edits.recorded;
    at->backspaces += deleted;
    if (length) {
        size_t needed = at->length + length + 1;
        if (needed > at->capacity) {
            at->capacity = at->capacity * 2 > needed ? at->capacity * 2 : needed;
            at->text = cog_realloc(at->text, at->capacity);
        }
        memcpy(at->text + at->length, inserted, length);
        at->length += length;
        at->text[at->length] = 0;
    }
    pthread_mutex_unlock(&edits.lock);
}

void cog_android_record_action_key(void) {
    pthread_mutex_lock(&edits.lock);
    edits.recorded.action_keys++;
    pthread_mutex_unlock(&edits.lock);
}

// A key pressed and released count times.
static void tap(cog_key key, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        cog_input_key(key, true);
        cog_input_key(key, false);
    }
}

void cog_android_take_text_edits(void) {
    // Swapped with the buffer taken last, so neither thread allocates once the buffers have grown.
    text_edits *taken = &edits.taken;
    taken->backspaces = taken->action_keys = 0;
    taken->length = 0;
    pthread_mutex_lock(&edits.lock);
    text_edits recorded = edits.recorded;
    edits.recorded = *taken;
    *taken = recorded;
    pthread_mutex_unlock(&edits.lock);
    tap(COG_KEY_BACKSPACE, taken->backspaces);
    if (taken->length) cog_input_text(taken->text);
    tap(COG_KEY_ENTER, taken->action_keys);
}

// Asks the activity to follow text input, through its followTextInput, which posts to the UI thread.
static void ask_to_follow(JNIEnv *env, jobject activity, void *) {
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jmethodID follow = (*env)->GetMethodID(env, activity_class, "followTextInput", "()V");
    (*env)->CallVoidMethod(env, activity, follow);
    (*env)->DeleteLocalRef(env, activity_class);
}

void cog_android_apply_text_input(const cog_window_changes *changes) {
    if (!changes->text_input_set) return;
    text_input_type = input_types[changes->text_input];
    cog_android_call_activity(ask_to_follow, nullptr);
}

int32_t cog_android_text_input_type(void) {
    return text_input_type;
}

jint cog_android_native_text_input_type(JNIEnv *, jclass) {
    return text_input_type;
}

void cog_android_native_text_edited(JNIEnv *env, jclass, jint deleted, jbyteArray inserted) {
    jsize length = (*env)->GetArrayLength(env, inserted);
    jbyte *bytes = length ? (*env)->GetByteArrayElements(env, inserted, nullptr) : nullptr;
    cog_android_record_text_edit(deleted > 0 ? (uint32_t)deleted : 0, (const char *)bytes, (size_t)length);
    if (bytes) (*env)->ReleaseByteArrayElements(env, inserted, bytes, JNI_ABORT);
}

void cog_android_native_action_key_pressed(JNIEnv *, jclass) {
    cog_android_record_action_key();
}
