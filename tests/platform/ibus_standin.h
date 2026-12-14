// A stand-in for IBus, which IBus's tests serve on the session bus dbus-run-session gives a child: it owns IBus's
// portal name, or IBus's own, and makes one input context, which records each ProcessKeyEvent it is handed and each
// FocusIn and FocusOut, and answers keys as the test sets: passing them over, committing text for one keysym, or never
// answering. It runs on a thread of its own, handling each message in the order it came, so a ping cog sends after a
// call is answered after it, and cog_ibus_sync then has every answer and signal the call made received.
//
// RUN_UNDER_DBUS runs a TEST_CHILD under dbus-run-session, skipping where that is missing.

#pragma once

// pthread's and setenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/linux/ibus.h"
#include "test.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// libdbus's calls the stand-in makes that cog does not, as dbus-1.0's headers 1.16 declare them.
dbus_bool_t dbus_threads_init_default(void);
dbus_bool_t dbus_bus_register(DBusConnection *connection, DBusError *error);
int dbus_bus_request_name(DBusConnection *connection, const char *name, unsigned int flags, DBusError *error);
DBusMessage *dbus_message_new_method_return(DBusMessage *method_call);
DBusMessage *dbus_message_new_signal(const char *path, const char *interface, const char *name);
dbus_bool_t dbus_message_is_method_call(DBusMessage *message, const char *interface, const char *method);
dbus_bool_t dbus_message_get_no_reply(DBusMessage *message);
void dbus_message_iter_init_append(DBusMessage *message, DBusMessageIter *iter);
dbus_bool_t dbus_message_iter_open_container(DBusMessageIter *iter, int type, const char *contained_signature,
                                             DBusMessageIter *sub);
dbus_bool_t dbus_message_iter_close_container(DBusMessageIter *iter, DBusMessageIter *sub);
dbus_bool_t dbus_message_iter_append_basic(DBusMessageIter *iter, int type, const void *value);

// DBUS_NAME_FLAG_DO_NOT_QUEUE, and request_name's answer for a name taken.
constexpr unsigned standin_name_flag_do_not_queue = 4;
constexpr int standin_name_primary_owner = 1;

#define STANDIN_DBUS_FUNCTIONS(X)                                                                                      \
    X(dbus_bus_register)                                                                                               \
    X(dbus_bus_request_name)                                                                                           \
    X(dbus_connection_open_private)                                                                                    \
    X(dbus_connection_pop_message)                                                                                     \
    X(dbus_connection_read_write)                                                                                      \
    X(dbus_connection_send)                                                                                            \
    X(dbus_message_append_args)                                                                                        \
    X(dbus_message_get_args)                                                                                           \
    X(dbus_message_get_no_reply)                                                                                       \
    X(dbus_message_get_type)                                                                                           \
    X(dbus_message_has_path)                                                                                           \
    X(dbus_message_is_method_call)                                                                                     \
    X(dbus_message_iter_append_basic)                                                                                  \
    X(dbus_message_iter_close_container)                                                                               \
    X(dbus_message_iter_init_append)                                                                                   \
    X(dbus_message_iter_open_container)                                                                                \
    X(dbus_message_new_method_return)                                                                                  \
    X(dbus_message_new_signal)                                                                                         \
    X(dbus_message_unref)                                                                                              \
    X(dbus_threads_init_default)

#define STANDIN_DBUS_FIELD(name) typeof(name) *name;
static struct {
    STANDIN_DBUS_FUNCTIONS(STANDIN_DBUS_FIELD)
} standin_dbus;
#undef STANDIN_DBUS_FIELD

// How the stand-in answers ProcessKeyEvent.
typedef enum standin_answer {
    STANDIN_PASSES,       // every key passed over
    STANDIN_COMMITS,      // committed_text committed for commit_keysym going down, which it takes, the rest passed
    STANDIN_NEVER_ANSWERS // no key answered
} standin_answer;

// The input context's object.
#define STANDIN_CONTEXT_PATH "/org/freedesktop/IBus/InputContext_1"

static struct {
    DBusConnection *connection;
    pthread_t thread;
    pthread_mutex_t lock;
    standin_answer answer;
    uint32_t commit_keysym;
    const char *committed_text;
    // What it was handed, under the lock: each key as "keysym code modifiers;", in hexadecimal, and the focus as
    // "in " and "out ".
    char keys[1024];
    char focus[256];
} standin = {.lock = PTHREAD_MUTEX_INITIALIZER};

// Why the stand-in cannot be served here, NULL when it can: libdbus is needed, and the session bus.
static const char *why_no_standin(void) {
    static bool tried;
    static const char *why;
    if (tried) return why;
    tried = true;
    void *library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!library) return why = "libdbus-1.so.3 could not be loaded";
#define STANDIN_DBUS_LOAD(name)                                                                                        \
    standin_dbus.name = (typeof(name) *)dlsym(library, #name);                                                         \
    if (!standin_dbus.name) return why = "libdbus-1.so.3 lacks " #name;
    STANDIN_DBUS_FUNCTIONS(STANDIN_DBUS_LOAD)
#undef STANDIN_DBUS_LOAD
    standin_dbus.dbus_threads_init_default();
    const char *address = getenv("DBUS_SESSION_BUS_ADDRESS");
    if (!address || !*address) return why = "DBUS_SESSION_BUS_ADDRESS is not set";
    return nullptr;
}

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

// Sends message, a reply or a signal, and lets it go.
static void standin_send(DBusMessage *message) {
    if (!message) return;
    standin_dbus.dbus_connection_send(standin.connection, message, nullptr);
    standin_dbus.dbus_message_unref(message);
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
    }
    // The rest, Peer's Ping among them, which the stand-in answers itself as it takes messages off the queue, and the
    // capability, are answered empty where an answer is wanted.
    if (!standin_dbus.dbus_message_get_no_reply(call))
        standin_send(standin_dbus.dbus_message_new_method_return(call));
}

static void *standin_serve(void *) {
    while (standin_dbus.dbus_connection_read_write(standin.connection, -1)) {
        DBusMessage *message;
        while ((message = standin_dbus.dbus_connection_pop_message(standin.connection))) {
            // Calls alone: the bus's signals, as NameAcquired, are no business of the stand-in's.
            if (standin_dbus.dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_METHOD_CALL) standin_handle(message);
            standin_dbus.dbus_message_unref(message);
        }
    }
    return nullptr;
}

// Serves the stand-in under name on the session bus, answering keys as answer: whether it could. It serves until the
// child exits.
static bool standin_start(const char *name, standin_answer answer) {
    if (why_no_standin()) return false;
    standin.answer = answer;
    standin.connection = standin_dbus.dbus_connection_open_private(getenv("DBUS_SESSION_BUS_ADDRESS"), nullptr);
    if (!standin.connection || !standin_dbus.dbus_bus_register(standin.connection, nullptr)) return false;
    if (standin_dbus.dbus_bus_request_name(standin.connection, name, standin_name_flag_do_not_queue, nullptr) !=
        standin_name_primary_owner)
        return false;
    return pthread_create(&standin.thread, nullptr, standin_serve, nullptr) == 0;
}

// Whether dbus-run-session can be run.
static bool has_dbus_run_session(void) {
    return system("command -v dbus-run-session >/dev/null 2>&1") == 0;
}

// Runs the TEST_CHILD name in a new process of this program under dbus-run-session, its own session bus, filling
// *child as SPAWN does; skips where dbus-run-session is not installed.
#define RUN_UNDER_DBUS(name, child)                                                                                    \
    do {                                                                                                               \
        if (!has_dbus_run_session()) SKIP("dbus-run-session is not installed, so no session bus can be made");      \
        char program_[1024];                                                                                           \
        ssize_t length_ = readlink("/proc/self/exe", program_, sizeof program_ - 1);                                   \
        CHECK(length_ > 0);                                                                                            \
        if (length_ <= 0) return;                                                                                      \
        program_[length_] = '\0';                                                                                      \
        RUN_PROGRAM(((const char *const[]){"/bin/sh", "-c", "exec dbus-run-session -- \"$0\" --child \"$1\"",         \
                                           program_, #name, nullptr}),                                                 \
                    (child));                                                                                          \
    } while (0)
