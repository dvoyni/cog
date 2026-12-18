// A stand-in for IBus, which IBus's tests serve on the session bus dbus-run-session gives a child, as dbus_standin.h
// serves it: it owns IBus's portal name, or IBus's own, and makes one input context, which records each ProcessKeyEvent
// it is handed, each FocusIn and FocusOut and each content type set, and answers keys as the test sets: passing them
// over, committing text for one keysym, or never answering. Since it handles each message in the order it came,
// cog_ibus_sync then has every answer and signal a call made received.

#pragma once

#include "dbus_standin.h"
#include "platform/linux/ibus.h"

// How the stand-in answers ProcessKeyEvent.
typedef enum standin_answer {
    STANDIN_PASSES,       // every key passed over
    STANDIN_COMMITS,      // committed_text committed for commit_keysym going down, which it takes, the rest passed
    STANDIN_NEVER_ANSWERS // no key answered
} standin_answer;

// The input context's object.
#define STANDIN_CONTEXT_PATH "/org/freedesktop/IBus/InputContext_1"

static struct {
    pthread_mutex_t lock;
    standin_answer answer;
    uint32_t commit_keysym;
    const char *committed_text;
    // What it was handed, under the lock: each key as "keysym code modifiers;", in hexadecimal, and the focus as
    // "in " and "out ", and each content type as "purpose hints;", in hexadecimal.
    char keys[1024];
    char focus[256];
    char content_types[256];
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

// CommitText of text, an IBusText in a variant with an empty IBusAttrList, as IBus sends it to everyone.
static void standin_commit(const char *text) {
    DBusMessage *signal =
        standin_dbus.dbus_message_new_signal(STANDIN_CONTEXT_PATH, COG_IBUS_INPUT_CONTEXT_INTERFACE, "CommitText");
    DBusMessageIter body, variant, ibus_text, attachments, attributes_variant, attributes, attribute_attachments,
        attribute_list;
    const char *type_name = "IBusText", *list_name = "IBusAttrList";
    standin_dbus.dbus_message_iter_init_append(signal, &body);
    standin_dbus.dbus_message_iter_open_container(&body, DBUS_TYPE_VARIANT, "(sa{sv}sv)", &variant);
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
    standin_dbus.dbus_message_iter_close_container(&attributes, &attribute_list);
    standin_dbus.dbus_message_iter_close_container(&attributes_variant, &attributes);
    standin_dbus.dbus_message_iter_close_container(&ibus_text, &attributes_variant);
    standin_dbus.dbus_message_iter_close_container(&variant, &ibus_text);
    standin_dbus.dbus_message_iter_close_container(&body, &variant);
    standin_send(signal);
}

static void standin_process_key(DBusMessage *call) {
    uint32_t keysym = 0, code = 0, modifiers = 0;
    standin_dbus.dbus_message_get_args(call, nullptr, DBUS_TYPE_UINT32, &keysym, DBUS_TYPE_UINT32, &code,
                                       DBUS_TYPE_UINT32, &modifiers, DBUS_TYPE_INVALID);
    char key[64];
    snprintf(key, sizeof key, "%x %x %x;", keysym, code, modifiers);
    standin_append(standin.keys, sizeof standin.keys, key);
    if (standin.answer == STANDIN_NEVER_ANSWERS) return;
    dbus_bool_t handled = standin.answer == STANDIN_COMMITS && keysym == standin.commit_keysym &&
                          !(modifiers & cog_ibus_release_mask);
    if (handled) standin_commit(standin.committed_text);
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
        if (standin_dbus.dbus_message_is_method_call(call, COG_IBUS_INPUT_CONTEXT_INTERFACE, "FocusOut"))
            standin_append(standin.focus, sizeof standin.focus, "out ");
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
