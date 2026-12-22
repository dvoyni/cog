// Typed text on Android, through CogActivity's hidden field (architecture.md, Input and Platform code; api.md, Input).
//
// Text input turned on, off or to another kind, as the window applies it at the next frame, asks the activity alive to
// follow it: its followTextInput posts to the UI thread, where the field reads the kind's InputType through
// textInputType, 0 while text input is off, and shows or hides the keyboard if that differs from what the field does,
// or takes the type and restarts the keyboard's input where only the kind changed. So the last post to run follows the
// last change whatever the order the posts came in, and an activity Android makes again follows it as it is made, even
// after a change made while no activity lived. Asked on while it is on, whatever the kind, the activity shows the
// keyboard again, which the player may have closed. Without CogActivity no call is made, and nothing is shown or logged.
//
// The field's watcher, on the UI thread, hands C each edit of its committed text: the code points deleted from the end
// of what C last saw, then the UTF-8 inserted, with the IME's composition as it stands, its selection in UTF-16 units.
// C records them, and the action key, under its own lock for the next frame, whose step 1 hands them to input: a
// Backspace pressed and released for each code point deleted, the text typed in the order it came, the last
// composition, its selection turned to bytes, and Enter for the action key. So a commit and the composition after it
// keep their order, and the Enter that follows a commit comes after it. The lock is a pthread mutex, since the UI
// thread runs beside cog's thread in single-thread mode too.
//
// The candidate area's caret, the line's height at its x, is kept for the field's input connection, which sends it as
// the CursorAnchorInfo of an IME that asks: a change of it asks the activity to follow text input as a change of kind
// does, but shows no keyboard the player closed, and the field reads it through textInputCaret.

#include "platform/builtin/platform.h"
#include "cog.h"
#include "core/api.h"

#include <pthread.h>
#include <string.h>

// What the field recorded since the last take.
typedef struct text_edits {
    uint32_t backspaces;
    uint32_t action_keys;
    char *text; // UTF-8, terminated once anything was typed; from core_api->alloc
    size_t length, capacity;
    bool composed; // the composition below was told
    char *composition; // UTF-8, terminated, from core_api->alloc
    size_t composition_capacity;
    uint32_t selection_start, selection_end; // in bytes
} text_edits;

static struct {
    pthread_mutex_t lock;
    text_edits recorded; // under the lock
    text_edits taken;    // the main thread's: the buffer the last take swapped out, reused by the next
    cog_rect caret;      // under the lock: the candidate area's caret in window pixels, a line zero wide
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

// Grows a buffer to hold needed bytes at least.
static void make_room(char **buffer, size_t *capacity, size_t needed) {
    if (needed <= *capacity) return;
    *capacity = *capacity * 2 > needed ? *capacity * 2 : needed;
    *buffer = core_api->realloc(*buffer, *capacity);
}

// The byte offset in length bytes of UTF-8 of an offset in UTF-16 units: the end past it, and a character's start
// inside a surrogate pair.
static uint32_t byte_offset(const char *utf8, size_t length, uint32_t units) {
    size_t at = 0;
    while (at < length) {
        unsigned char lead = (unsigned char)utf8[at];
        size_t size = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        uint32_t character_units = size == 4 ? 2 : 1;
        if (units < character_units) break;
        units -= character_units;
        at += size;
    }
    return (uint32_t)(at < length ? at : length);
}

void cog_android_record_text_edit(uint32_t deleted, const char *inserted, size_t length, const char *composition,
                                  size_t composition_length, uint32_t selection_start, uint32_t selection_end) {
    pthread_mutex_lock(&edits.lock);
    text_edits *at = &edits.recorded;
    at->backspaces += deleted;
    if (length) {
        make_room(&at->text, &at->capacity, at->length + length + 1);
        memcpy(at->text + at->length, inserted, length);
        at->length += length;
        at->text[at->length] = 0;
    }
    make_room(&at->composition, &at->composition_capacity, composition_length + 1);
    if (composition_length) memcpy(at->composition, composition, composition_length);
    at->composition[composition_length] = 0;
    at->selection_start = byte_offset(composition, composition_length, selection_start);
    at->selection_end = byte_offset(composition, composition_length, selection_end);
    at->composed = true;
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
    taken->composed = false;
    pthread_mutex_lock(&edits.lock);
    text_edits recorded = edits.recorded;
    edits.recorded = *taken;
    *taken = recorded;
    pthread_mutex_unlock(&edits.lock);
    tap(COG_KEY_BACKSPACE, taken->backspaces);
    if (taken->length) cog_input_text(taken->text);
    if (taken->composed) cog_input_composition(taken->composition, taken->selection_start, taken->selection_end);
    tap(COG_KEY_ENTER, taken->action_keys);
}

// Asks the activity to follow text input, through its followTextInput, which posts to the UI thread: payload is whether
// the game set text input, not its candidate area alone.
static void ask_to_follow(JNIEnv *env, jobject activity, void *payload) {
    const bool *asked = payload;
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jmethodID follow = (*env)->GetMethodID(env, activity_class, "followTextInput", "(Z)V");
    (*env)->CallVoidMethod(env, activity, follow, (jboolean)*asked);
    (*env)->DeleteLocalRef(env, activity_class);
}

void cog_android_apply_text_input(const cog_window_changes *changes) {
    if (changes->text_input_set) text_input_type = input_types[changes->text_input];
    if (changes->text_input_area_set) {
        cog_rect area = changes->text_input_area;
        pthread_mutex_lock(&edits.lock);
        edits.caret = (cog_rect){area.x + changes->text_input_caret_x, area.y, 0, area.h};
        pthread_mutex_unlock(&edits.lock);
    }
    bool asked = changes->text_input_set;
    if (asked || changes->text_input_area_set) cog_android_call_activity(ask_to_follow, &asked);
}

int32_t cog_android_text_input_type(void) {
    return text_input_type;
}

cog_rect cog_android_text_input_caret(void) {
    pthread_mutex_lock(&edits.lock);
    cog_rect caret = edits.caret;
    pthread_mutex_unlock(&edits.lock);
    return caret;
}

jint cog_android_native_text_input_type(JNIEnv *, jclass) {
    return text_input_type;
}

jfloatArray cog_android_native_text_input_caret(JNIEnv *env, jclass) {
    cog_rect line = cog_android_text_input_caret();
    jfloat values[] = {line.x, line.y, line.y + line.h};
    jfloatArray array = (*env)->NewFloatArray(env, 3);
    if (array) (*env)->SetFloatArrayRegion(env, array, 0, 3, values);
    return array;
}

// A byte array's elements, or NULL for an empty one, which JNI_ABORT releases unchanged.
static jbyte *bytes_of(JNIEnv *env, jbyteArray array, jsize *length) {
    *length = (*env)->GetArrayLength(env, array);
    return *length ? (*env)->GetByteArrayElements(env, array, nullptr) : nullptr;
}

void cog_android_native_text_edited(JNIEnv *env, jclass, jint deleted, jbyteArray inserted, jbyteArray composition,
                                    jint selection_start, jint selection_end) {
    jsize inserted_length, composition_length;
    jbyte *inserted_bytes = bytes_of(env, inserted, &inserted_length);
    jbyte *composition_bytes = bytes_of(env, composition, &composition_length);
    cog_android_record_text_edit(deleted > 0 ? (uint32_t)deleted : 0, (const char *)inserted_bytes,
                                 (size_t)inserted_length, (const char *)composition_bytes, (size_t)composition_length,
                                 selection_start > 0 ? (uint32_t)selection_start : 0,
                                 selection_end > 0 ? (uint32_t)selection_end : 0);
    if (inserted_bytes) (*env)->ReleaseByteArrayElements(env, inserted, inserted_bytes, JNI_ABORT);
    if (composition_bytes) (*env)->ReleaseByteArrayElements(env, composition, composition_bytes, JNI_ABORT);
}

void cog_android_native_action_key_pressed(JNIEnv *, jclass) {
    cog_android_record_action_key();
}
