// A stand-in for IBus, which IBus's tests serve on the session bus dbus-run-session gives a child, as dbus_standin.h
// serves it: it owns IBus's portal name, or IBus's own, and makes one input context, which records each ProcessKeyEvent
// it is handed, each FocusIn and FocusOut, each content type and each cursor location set, and answers keys as the test
// sets: passing them over, committing text for one keysym, composing a preedit, or never answering. Since it handles
// each message in the order it came, cog_ibus_sync then has every answer and signal a call made received.

#pragma once

#include "dbus_standin.h"
#include "platform/builtin/linux/ibus.h"

// How the stand-in answers ProcessKeyEvent.
typedef enum standin_answer {
    STANDIN_PASSES,       // every key passed over
    STANDIN_COMMITS,      // committed_text committed for commit_keysym going down, which it takes, the rest passed
    STANDIN_COMPOSES,     // each letter going down taken, adding あ to the preedit, and Return going down with a
                          // preedit taken, committing it, as FocusOut commits it; the rest passed
    STANDIN_NEVER_ANSWERS // no key answered
} standin_answer;

// The input context's object.
#define STANDIN_CONTEXT_PATH "/org/freedesktop/IBus/InputContext_1"

static struct {
    pthread_mutex_t lock;
    standin_answer answer;
    uint32_t commit_keysym;
    const char *committed_text;
    // The preedit composed, in characters, each あ.
    uint32_t preedit_length;
    // What it was handed, under the lock: each key as "keysym code modifiers;", in hexadecimal, and the focus as
    // "in " and "out ", each content type as "purpose hints;", in hexadecimal, and each cursor location as
    // "root x y w h;" or "relative x y w h;".
    char keys[1024];
    char focus[256];
    char content_types[256];
    char locations[256];
} standin = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void standin_append(char *record, size_t size, const char *text) {
    pthread_mutex_lock(&standin.lock);
    size_t length = strlen(record);
    snprintf(record + length, size - length, "%s", text);
    pthread_mutex_unlock(&standin.lock);
}

// What it was handed so far, into copy.
static void standin_read(const char *record, char *copy, size_t size) {
    pthread_mutex_lock(&standin.lock);
    snprintf(copy, size, "%s", record);
    pthread_mutex_unlock(&standin.lock);
}

// Appends text to body as an IBusText in a variant, its IBusAttrList empty, or, where highlighted_start is below
// highlighted_end, with an underline from its start to highlighted_end and a background over the characters from
// highlighted_start to highlighted_end, as engines mark the clause being converted.
static void standin_append_text(DBusMessageIter *body, const char *text, uint32_t highlighted_start,
                                uint32_t highlighted_end) {
    DBusMessageIter variant, ibus_text, attachments, attributes_variant, attributes, attribute_attachments,
        attribute_list;
    const char *type_name = "IBusText", *list_name = "IBusAttrList";
    standin_dbus.dbus_message_iter_open_container(body, DBUS_TYPE_VARIANT, "(sa{sv}sv)", &variant);
    standin_dbus.dbus_message_iter_open_container(&variant, DBUS_TYPE_STRUCT, nullptr, &ibus_text);
    standin_dbus.dbus_message_iter_append_basic(&ibus_text, DBUS_TYPE_STRING, &type_name);
    standin_dbus.dbus_message_iter_open_container(&ibus_text, DBUS_TYPE_ARRAY, "{sv}", &attachments);
    standin_dbus.dbus_message_iter_close_container(&ibus_text, &attachments);
    standin_dbus.dbus_message_iter_append_basic(&ibus_text, DBUS_TYPE_STRING, &text);
    standin_dbus.dbus_message_iter_open_container(&ibus_text, DBUS_TYPE_VARIANT, "(sa{sv}av)", &attributes_variant);
    standin_dbus.dbus_message_iter_open_container(&attributes_variant, DBUS_TYPE_STRUCT, nullptr, &attributes);
    standin_dbus.dbus_message_iter_append_basic(&attributes, DBUS_TYPE_STRING, &list_name);
    standin_dbus.dbus_message_iter_open_container(&attributes, DBUS_TYPE_ARRAY, "{sv}", &attribute_attachments);
    standin_dbus.dbus_message_iter_close_container(&attributes, &attribute_attachments);
    standin_dbus.dbus_message_iter_open_container(&attributes, DBUS_TYPE_ARRAY, "v", &attribute_list);
    if (highlighted_start < highlighted_end) {
        // IBUS_ATTR_TYPE_UNDERLINE with IBUS_ATTR_UNDERLINE_SINGLE, then IBUS_ATTR_TYPE_BACKGROUND.
        uint32_t marks[2][4] = {{1, 1, 0, highlighted_end},
                                {cog_ibus_attribute_background, 0xC0C0C0, highlighted_start, highlighted_end}};
        for (int i = 0; i < 2; i++) {
            DBusMessageIter mark_variant, mark, mark_attachments;
            const char *mark_name = "IBusAttribute";
            standin_dbus.dbus_message_iter_open_container(&attribute_list, DBUS_TYPE_VARIANT, "(sa{sv}uuuu)",
                                                          &mark_variant);
            standin_dbus.dbus_message_iter_open_container(&mark_variant, DBUS_TYPE_STRUCT, nullptr, &mark);
            standin_dbus.dbus_message_iter_append_basic(&mark, DBUS_TYPE_STRING, &mark_name);
            standin_dbus.dbus_message_iter_open_container(&mark, DBUS_TYPE_ARRAY, "{sv}", &mark_attachments);
            standin_dbus.dbus_message_iter_close_container(&mark, &mark_attachments);
            for (int field = 0; field < 4; field++)
                standin_dbus.dbus_message_iter_append_basic(&mark, DBUS_TYPE_UINT32, &marks[i][field]);
            standin_dbus.dbus_message_iter_close_container(&mark_variant, &mark);
            standin_dbus.dbus_message_iter_close_container(&attribute_list, &mark_variant);
        }
    }
    standin_dbus.dbus_message_iter_close_container(&attributes, &attribute_list);
    standin_dbus.dbus_message_iter_close_container(&attributes_variant, &attributes);
    standin_dbus.dbus_message_iter_close_container(&ibus_text, &attributes_variant);
    standin_dbus.dbus_message_iter_close_container(&variant, &ibus_text);
    standin_dbus.dbus_message_iter_close_container(body, &variant);
}

// CommitText of text, an IBusText in a variant with an empty IBusAttrList, as IBus sends it to everyone.
static void standin_commit(const char *text) {
    DBusMessage *signal =
        standin_dbus.dbus_message_new_signal(STANDIN_CONTEXT_PATH, COG_IBUS_INPUT_CONTEXT_INTERFACE, "CommitText");
    DBusMessageIter body;
    standin_dbus.dbus_message_iter_init_append(signal, &body);
    standin_append_text(&body, text, 0, 0);
    standin_send(signal);
}

// The preedit composed, preedit_length あ, into text.
static void standin_preedit_text(char *text, size_t size) {
    text[0] = '\0';
    for (uint32_t i = 0; i < standin.preedit_length; i++) snprintf(text + strlen(text), size - strlen(text), "あ");
}

// UpdatePreeditText of the preedit, visible, its cursor at its end, its last character the background's where it has
// two or more.
static void standin_update_preedit(void) {
    char text[64];
    standin_preedit_text(text, sizeof text);
    DBusMessage *signal = standin_dbus.dbus_message_new_signal(STANDIN_CONTEXT_PATH, COG_IBUS_INPUT_CONTEXT_INTERFACE,
                                                               "UpdatePreeditText");
    DBusMessageIter body;
    standin_dbus.dbus_message_iter_init_append(signal, &body);
    uint32_t length = standin.preedit_length, highlighted_start = length >= 2 ? length - 1 : 0;
    standin_append_text(&body, text, highlighted_start, length >= 2 ? length : 0);
    dbus_bool_t visible = true;
    standin_dbus.dbus_message_iter_append_basic(&body, DBUS_TYPE_UINT32, &length);
    standin_dbus.dbus_message_iter_append_basic(&body, DBUS_TYPE_BOOLEAN, &visible);
    standin_send(signal);
}

// The preedit committed and hidden, where there is one.
static void standin_commit_preedit(void) {
    if (!standin.preedit_length) return;
    char text[64];
    standin_preedit_text(text, sizeof text);
    standin.preedit_length = 0;
    standin_commit(text);
    standin_send(standin_dbus.dbus_message_new_signal(STANDIN_CONTEXT_PATH, COG_IBUS_INPUT_CONTEXT_INTERFACE,
                                                      "HidePreeditText"));
}

// Whether the composing stand-in takes keysym going down: a letter, which it composes, or Return with a preedit, which
// commits it.
static bool standin_compose(uint32_t keysym) {
    if (keysym >= XKB_KEY_a && keysym <= XKB_KEY_z) {
        standin.preedit_length++;
        standin_update_preedit();
        return true;
    }
    if (keysym != XKB_KEY_Return || !standin.preedit_length) return false;
    standin_commit_preedit();
    return true;
}

static void standin_process_key(DBusMessage *call) {
    uint32_t keysym = 0, code = 0, modifiers = 0;
    standin_dbus.dbus_message_get_args(call, nullptr, DBUS_TYPE_UINT32, &keysym, DBUS_TYPE_UINT32, &code,
                                       DBUS_TYPE_UINT32, &modifiers, DBUS_TYPE_INVALID);
    char key[64];
    snprintf(key, sizeof key, "%x %x %x;", keysym, code, modifiers);
    standin_append(standin.keys, sizeof standin.keys, key);
    if (standin.answer == STANDIN_NEVER_ANSWERS) return;
    bool down = !(modifiers & cog_ibus_release_mask);
    dbus_bool_t handled = false;
    if (standin.answer == STANDIN_COMMITS && keysym == standin.commit_keysym && down) {
        handled = true;
        standin_commit(standin.committed_text);
    } else if (standin.answer == STANDIN_COMPOSES && down) {
        handled = standin_compose(keysym);
    }
    DBusMessage *reply = standin_dbus.dbus_message_new_method_return(call);
    if (reply) standin_dbus.dbus_message_append_args(reply, DBUS_TYPE_BOOLEAN, &handled, DBUS_TYPE_INVALID);
    standin_send(reply);
}

// The ContentType property set: its purpose and hints, a (uu) in a variant after the interface's and property's names.
static void standin_set_property(DBusMessage *call) {
    DBusMessageIter body, variant, content_type;
    const char *interface = "", *property = "";
    uint32_t purpose = 0, hints = 0;
    if (!standin_dbus.dbus_message_iter_init(call, &body)) return;
    standin_dbus.dbus_message_iter_get_basic(&body, &interface);
    standin_dbus.dbus_message_iter_next(&body);
    standin_dbus.dbus_message_iter_get_basic(&body, &property);
    standin_dbus.dbus_message_iter_next(&body);
    if (strcmp(interface, COG_IBUS_INPUT_CONTEXT_INTERFACE) != 0 || strcmp(property, "ContentType") != 0) return;
    standin_dbus.dbus_message_iter_recurse(&body, &variant);
    standin_dbus.dbus_message_iter_recurse(&variant, &content_type);
    standin_dbus.dbus_message_iter_get_basic(&content_type, &purpose);
    standin_dbus.dbus_message_iter_next(&content_type);
    standin_dbus.dbus_message_iter_get_basic(&content_type, &hints);
    char record[32];
    snprintf(record, sizeof record, "%x %x;", purpose, hints);
    standin_append(standin.content_types, sizeof standin.content_types, record);
}

// SetCursorLocation or SetCursorLocationRelative, (iiii), recorded with the word given.
static void standin_set_location(DBusMessage *call, const char *word) {
    int32_t x = 0, y = 0, w = 0, h = 0;
    standin_dbus.dbus_message_get_args(call, nullptr, DBUS_TYPE_INT32, &x, DBUS_TYPE_INT32, &y, DBUS_TYPE_INT32, &w,
                                       DBUS_TYPE_INT32, &h, DBUS_TYPE_INVALID);
    char record[64];
    snprintf(record, sizeof record, "%s %d %d %d %d;", word, x, y, w, h);
    standin_append(standin.locations, sizeof standin.locations, record);
}

static void standin_handle(DBusMessage *call) {
    if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_PORTAL_INTERFACE, "CreateInputContext") ||
        standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INTERFACE, "CreateInputContext")) {
        DBusMessage *reply = standin_dbus.dbus_message_new_method_return(call);
        const char *path = STANDIN_CONTEXT_PATH;
        if (reply) standin_dbus.dbus_message_append_args(reply, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID);
        standin_send(reply);
        return;
    }
    if (standin_dbus.dbus_message_has_path(call, STANDIN_CONTEXT_PATH)) {
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE, "ProcessKeyEvent")) {
            standin_process_key(call);
            return;
        }
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE, "FocusIn"))
            standin_append(standin.focus, sizeof standin.focus, "in ");
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE, "FocusOut")) {
            standin_append(standin.focus, sizeof standin.focus, "out ");
            // As IBus commits an engine's preedit of IBUS_ENGINE_PREEDIT_COMMIT's mode as the focus goes.
            standin_commit_preedit();
        }
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE, "SetCursorLocation"))
            standin_set_location(call, "root");
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE,
                                                     "SetCursorLocationRelative"))
            standin_set_location(call, "relative");
        if (standin_dbus.dbus_message_is_method_call(call, "org.freedesktop.DBus.Properties", "Set"))
            standin_set_property(call);
    }
    // The rest, Peer's Ping among them, which the stand-in answers itself as it takes messages off the queue, and the
    // capability, are answered empty where an answer is wanted.
    if (!standin_dbus.dbus_message_get_no_reply(call))
        standin_send(standin_dbus.dbus_message_new_method_return(call));
}

// Serves the stand-in under name on the session bus, answering keys as answer: whether it could. It serves until the
// child exits.
static bool standin_start(const char *name, standin_answer answer) {
    standin.answer = answer;
    return standin_serve_as(name, standin_handle);
}
