// What D-Bus stand-ins share, each served by a test on the session bus dbus-run-session gives a child: libdbus's calls
// a service makes, a connection owning the service's name, and a thread of its own handing each call to the stand-in's
// handler in the order it came, so a ping cog sends after a call is answered after it. IBus's stand-in
// (ibus_standin.h) and the session's screensaver's (device_tests.c) are served so.
//
// RUN_UNDER_DBUS runs a TEST_CHILD under dbus-run-session, skipping where that is missing.

#pragma once

// pthread's and setenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/linux/dbus.h"
#include "test.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// libdbus's calls a stand-in makes that cog does not, as dbus-1.0's headers 1.16 declare them.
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

// The stand-in's connection, its thread, and the handler it hands each call to.
static struct {
    DBusConnection *connection;
    pthread_t thread;
    void (*handle)(DBusMessage *call);
} standin_service;

// Why a stand-in cannot be served here, NULL when it can: libdbus is needed, and the session bus.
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

// Sends message, a reply or a signal, and lets it go.
static void standin_send(DBusMessage *message) {
    if (!message) return;
    standin_dbus.dbus_connection_send(standin_service.connection, message, nullptr);
    standin_dbus.dbus_message_unref(message);
}

static void *standin_serve(void *) {
    while (standin_dbus.dbus_connection_read_write(standin_service.connection, -1)) {
        DBusMessage *message;
        while ((message = standin_dbus.dbus_connection_pop_message(standin_service.connection))) {
            // Calls alone: the bus's signals, as NameAcquired, are no business of the stand-in's.
            if (standin_dbus.dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_METHOD_CALL)
                standin_service.handle(message);
            standin_dbus.dbus_message_unref(message);
        }
    }
    return nullptr;
}

// Serves a stand-in under name on the session bus, handing each call to handle on its thread: whether it could. It
// serves until the child exits.
static bool standin_serve_as(const char *name, void (*handle)(DBusMessage *call)) {
    if (why_no_standin()) return false;
    standin_service.handle = handle;
    standin_service.connection =
        standin_dbus.dbus_connection_open_private(getenv("DBUS_SESSION_BUS_ADDRESS"), nullptr);
    if (!standin_service.connection || !standin_dbus.dbus_bus_register(standin_service.connection, nullptr))
        return false;
    if (standin_dbus.dbus_bus_request_name(standin_service.connection, name, standin_name_flag_do_not_queue,
                                           nullptr) != standin_name_primary_owner)
        return false;
    return pthread_create(&standin_service.thread, nullptr, standin_serve, nullptr) == 0;
}

// Whether dbus-run-session can be run.
static bool has_dbus_run_session(void) {
    return system("command -v dbus-run-session >/dev/null 2>&1") == 0;
}

// The session bus's configuration a child gets: dbus's own session configuration without its service directories,
// which are the machine's, so nothing installed there, such as IBus's portal, is started on it, and only what the test
// serves answers.
static const char standin_bus_configuration[] = "<busconfig>\n"
                                                "  <type>session</type>\n"
                                                "  <listen>unix:tmpdir=/tmp</listen>\n"
                                                "  <auth>EXTERNAL</auth>\n"
                                                "  <policy context=\"default\">\n"
                                                "    <allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
                                                "    <allow eavesdrop=\"true\"/>\n"
                                                "    <allow own=\"*\"/>\n"
                                                "  </policy>\n"
                                                "</busconfig>\n";

// Writes that configuration into a file of its own under /tmp, its path into path: whether it could.
static bool write_bus_configuration(char *path, size_t size) {
    snprintf(path, size, "/tmp/cog-bus-XXXXXX");
    int file = mkstemp(path);
    if (file < 0) return false;
    size_t length = sizeof standin_bus_configuration - 1;
    bool written = write(file, standin_bus_configuration, length) == (ssize_t)length;
    return close(file) == 0 && written;
}

// Runs the TEST_CHILD name in a new process of this program under dbus-run-session, its own session bus, configured
// as standin_bus_configuration says, filling *child as SPAWN does; skips where dbus-run-session is not installed.
#define RUN_UNDER_DBUS(name, child)                                                                                    \
    do {                                                                                                               \
        if (!has_dbus_run_session()) SKIP("dbus-run-session is not installed, so no session bus can be made");      \
        char program_[1024];                                                                                           \
        ssize_t length_ = readlink("/proc/self/exe", program_, sizeof program_ - 1);                                   \
        CHECK(length_ > 0);                                                                                            \
        if (length_ <= 0) return;                                                                                      \
        program_[length_] = '\0';                                                                                      \
        char configuration_[32];                                                                                       \
        bool configured_ = write_bus_configuration(configuration_, sizeof configuration_);                            \
        CHECK(configured_);                                                                                            \
        if (!configured_) return;                                                                                      \
        bool ran_ = test_run_program(                                                                                  \
            (const char *const[]){"/bin/sh", "-c",                                                                     \
                                  "exec dbus-run-session --config-file=\"$2\" -- \"$0\" --child \"$1\"", program_,    \
                                  #name, configuration_, nullptr},                                                     \
            (child), __FILE__, __LINE__);                                                                              \
        unlink(configuration_);                                                                                        \
        if (!ran_) return;                                                                                             \
    } while (0)
