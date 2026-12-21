// What D-Bus stand-ins share, each served by a test on the session bus dbus-run-session gives a child: libdbus's calls
// a service makes, a connection owning the service's name, and a thread of its own handing each call to the stand-in's
// handler in the order it came, so a ping cog sends after a call is answered after it. IBus's stand-in
// (ibus_standin.h) and the session's screensaver's (device_tests.c) are served so.
//
// RUN_UNDER_DBUS runs a TEST_CHILD on a bus dbus-run-session gives, skipping where that is missing.

#pragma once

// pthread's and setenv, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/builtin/linux/dbus.h"
#include "test.h"

#include <dlfcn.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

// libdbus's calls a stand-in makes that cog does not, as dbus-1.0's headers 1.16 declare them.
dbus_bool_t dbus_threads_init_default(void);
dbus_bool_t dbus_bus_register(DBusConnection *connection, DBusError *error);
int dbus_bus_request_name(DBusConnection *connection, const char *name, unsigned int flags, DBusError *error);
DBusMessage *dbus_message_new_method_return(DBusMessage *method_call);
DBusMessage *dbus_message_new_signal(const char *path, const char *interface, const char *name);
dbus_bool_t dbus_message_is_method_call(DBusMessage *message, const char *interface, const char *method);
dbus_bool_t dbus_message_get_no_reply(DBusMessage *message);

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
    X(dbus_message_iter_get_basic)                                                                                     \
    X(dbus_message_iter_init)                                                                                          \
    X(dbus_message_iter_init_append)                                                                                   \
    X(dbus_message_iter_next)                                                                                          \
    X(dbus_message_iter_open_container)                                                                                \
    X(dbus_message_iter_recurse)                                                                                       \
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

// A session bus of a child's own, which dbus-run-session gives the shell it runs: the socket the shell's stdin and
// stdout are, dbus-run-session's process, and the bus this process had before it, or NULL.
typedef struct {
    FILE *shell;
    pid_t process;
    char *before;
} standin_bus;

static void set_session_bus(const char *address) {
    if (address)
        setenv("DBUS_SESSION_BUS_ADDRESS", address, 1);
    else
        unsetenv("DBUS_SESSION_BUS_ADDRESS");
}

// Ends the bus, its shell's stdin closed, and gives this process back the bus it had.
static void end_bus(standin_bus *bus) {
    fclose(bus->shell);
    waitpid(bus->process, nullptr, 0);
    set_session_bus(bus->before);
    free(bus->before);
}

// Starts a session bus configured as standin_bus_configuration says, and names it in this process's environment,
// where its children find it: whether it could. end_bus ends it.
static bool start_bus(standin_bus *bus) {
    char configuration[32], option[64];
    if (!write_bus_configuration(configuration, sizeof configuration)) return false;
    snprintf(option, sizeof option, "--config-file=%s", configuration);
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) != 0) return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDIN_FILENO);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    // The shell gives the bus's address, then lives until its stdin ends.
    const char *argv[] = {"dbus-run-session", option, "--", "/bin/sh", "-c",
                          "echo \"$DBUS_SESSION_BUS_ADDRESS\"; read -r _", nullptr};
    int error = posix_spawnp(&bus->process, argv[0], &actions, nullptr, (char *const *)argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (error) {
        close(ends[0]);
        unlink(configuration);
        return false;
    }
    bus->shell = fdopen(ends[0], "r");
    char address[256] = "";
    fgets(address, sizeof address, bus->shell);
    address[strcspn(address, "\n")] = '\0';
    unlink(configuration);
    const char *before = getenv("DBUS_SESSION_BUS_ADDRESS");
    bus->before = before ? strdup(before) : nullptr;
    set_session_bus(address);
    if (!address[0]) end_bus(bus);
    return address[0];
}

// Runs the TEST_CHILD name as SPAWN does, on a session bus of its own, configured as standin_bus_configuration says,
// filling *child; skips where dbus-run-session is not installed.
#define RUN_UNDER_DBUS(name, child)                                                                                    \
    do {                                                                                                               \
        if (!has_dbus_run_session()) SKIP("dbus-run-session is not installed, so no session bus can be made");      \
        standin_bus bus_;                                                                                              \
        CHECK(start_bus(&bus_));                                                                                       \
        bool ran_ = test_spawn(#name, (child), __FILE__, __LINE__);                                                    \
        end_bus(&bus_);                                                                                                \
        if (!ran_) return;                                                                                             \
    } while (0)
