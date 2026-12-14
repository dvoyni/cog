// Linux's answers to platform info and the device calls, on X11 and Wayland alike (api.md, Platform info, Device;
// architecture.md, Platform info and device; platform.h): the version is uname's release, since distributions share
// no version, the device from DMI, or the device tree's model on arm64, the CPU's name from /proc/cpuinfo, the cores
// online, the RAM from /proc/meminfo, and the language from LC_ALL, LC_MESSAGES, then LANG. URLs open through
// xdg-open, started without waiting and leaving no zombie, as SDL starts it. Linux does not vibrate.
//
// Keep-awake inhibits the session's org.freedesktop.ScreenSaver over D-Bus wherever the session answers, the one way
// that keeps a game awake over XWayland under GNOME, beside the window's own: X11's screensaver reset and Wayland's
// idle inhibitor (x11_window.c, wayland_window.c). Inhibit is asked over a connection of its own, waiting only for the
// bus's answer to Hello, not for Inhibit's, which is read as the inhibition is let go: its cookie then hands it back
// with UnInhibit. An inhibition not answered yet ends as the connection closes, as the session ends one whose
// connection is gone, so the connection closes each time keep-awake is let go.

// fork's and program_invocation_short_name, which glibc declares under -std=c23 only when asked, before the first
// header.
#define _GNU_SOURCE

#include "core/core.h"
#include "platform/linux/dbus.h"
#include "platform/linux/wayland.h"
#include "platform/linux/x11.h"
#include "platform/platform.h"
#include "cog.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

// ---- Platform info

// The first line of the file at path into to, the newline and the spaces at its end dropped; "" where it cannot be
// read. The device tree's strings end in a NUL, which ends the line too.
static void read_first_line(const char *path, char *to, size_t size) {
    to[0] = '\0';
    FILE *file = fopen(path, "r");
    if (!file) return;
    if (!fgets(to, (int)size, file)) to[0] = '\0';
    fclose(file);
    size_t length = strcspn(to, "\n");
    while (length && to[length - 1] == ' ') length--;
    to[length] = '\0';
}

// The value of the first "name : value" line of the file at path, as /proc/cpuinfo and /proc/meminfo give them, into
// to: whether there is one.
static bool read_field(const char *path, const char *name, char *to, size_t size) {
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char line[512];
    size_t name_length = strlen(name);
    bool found = false;
    while (!found && fgets(line, sizeof line, file)) {
        if (strncmp(line, name, name_length) != 0) continue;
        const char *value = line + name_length;
        value += strspn(value, " \t");
        if (*value != ':') continue;
        value += 1 + strspn(value + 1, " \t");
        snprintf(to, size, "%.*s", (int)strcspn(value, "\n"), value);
        found = true;
    }
    fclose(file);
    return found;
}

// A field of /proc/meminfo, given in kB, in bytes; 0 where it cannot be read.
static uint64_t read_memory_field(const char *name) {
    char value[64];
    return read_field("/proc/meminfo", name, value, sizeof value) ? strtoull(value, nullptr, 10) * 1024 : 0;
}

// The first of LC_ALL, LC_MESSAGES and LANG that is set, as the C library picks the messages' language, into to; ""
// where none is.
static void read_language(char *to, size_t size) {
    static const char *const names[] = {"LC_ALL", "LC_MESSAGES", "LANG"};
    to[0] = '\0';
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        const char *value = getenv(names[i]);
        if (value && *value) {
            snprintf(to, size, "%s", value);
            return;
        }
    }
}

void cog_system_read_info(cog_system_info *info) {
    snprintf(info->os_name, sizeof info->os_name, "Linux");
    struct utsname system;
    if (uname(&system) == 0) snprintf(info->os_version, sizeof info->os_version, "%s", system.release);
    read_first_line("/sys/class/dmi/id/sys_vendor", info->device_vendor, sizeof info->device_vendor);
    read_first_line("/sys/class/dmi/id/product_name", info->device_name, sizeof info->device_name);
    if (!*info->device_name) read_first_line("/proc/device-tree/model", info->device_name, sizeof info->device_name);
    read_field("/proc/cpuinfo", "model name", info->cpu_name, sizeof info->cpu_name);
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    info->cpu_cores = cores > 0 ? (uint32_t)cores : 0;
    info->ram_total = read_memory_field("MemTotal");
    read_language(info->locale, sizeof info->locale);
}

uint64_t cog_system_ram_available(void) {
    return read_memory_field("MemAvailable");
}

// ---- URLs

// The first executable file called name in a folder PATH names, the current folder for an empty entry, as execvp
// searches, into path: whether there is one.
static bool find_on_path(const char *name, char *path, size_t size) {
    const char *folders = getenv("PATH");
    if (!folders) return false;
    for (const char *folder = folders;; folder++) {
        size_t length = strcspn(folder, ":");
        int written = length ? snprintf(path, size, "%.*s/%s", (int)length, folder, name)
                             : snprintf(path, size, "./%s", name);
        if (written > 0 && (size_t)written < size && access(path, X_OK) == 0) return true;
        folder += length;
        if (!*folder) return false;
    }
}

// xdg-open is started by a child that exits at once, which is waited for, so that its own child, xdg-open, is
// reparented and reaped by the system, and the game is left no zombie, as SDL starts it. Between fork and exec the
// children make only async-signal-safe calls.
void cog_system_open_url(const char *url) {
    char program[PATH_MAX];
    if (!find_on_path("xdg-open", program, sizeof program)) {
        cog_fail_later("%s: there is no xdg-open on PATH to open it", url);
        return;
    }
    char *const arguments[] = {"xdg-open", (char *)url, nullptr};
    pid_t child = fork();
    if (child == 0) {
        pid_t opener = fork();
        if (opener == 0) {
            execv(program, arguments);
            _exit(127);
        }
        _exit(opener < 0);
    }
    int status = 0;
    if (child > 0)
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    if (child < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        cog_fail_later("%s: xdg-open could not be started", url);
}

// ---- Keep-awake

#define SCREENSAVER_SERVICE "org.freedesktop.ScreenSaver"
#define SCREENSAVER_PATH "/org/freedesktop/ScreenSaver"
#define SCREENSAVER_INTERFACE "org.freedesktop.ScreenSaver"

// Why Inhibit is asked, as SDL tells it.
static const char inhibit_reason[] = "Playing a game";

static bool kept_awake;

// The session's screensaver inhibited: the connection Inhibit was asked over, NULL while none was, and the call's
// serial.
static struct {
    DBusConnection *connection;
    dbus_uint32_t inhibit_call;
} screensaver;

static void close_connection(DBusConnection *connection) {
    cog_dbus.dbus_connection_close(connection);
    cog_dbus.dbus_connection_unref(connection);
}

// A connection of its own to the session bus, Hello, which a bus needs first, answered, which authenticates it: NULL
// where the session has no bus, libdbus does not load or the bus does not answer.
static DBusConnection *connect_to_session_bus(void) {
    char address[512];
    cog_dbus_session_bus_address(address, sizeof address);
    if (!*address || !cog_dbus_load()) return nullptr;
    DBusConnection *connection = cog_dbus.dbus_connection_open_private(address, nullptr);
    if (!connection) return nullptr;
    DBusMessage *hello = cog_dbus.dbus_message_new_method_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                               "org.freedesktop.DBus", "Hello");
    DBusMessage *welcome =
        hello ? cog_dbus.dbus_connection_send_with_reply_and_block(connection, hello, cog_dbus_timeout_default, nullptr)
              : nullptr;
    if (hello) cog_dbus.dbus_message_unref(hello);
    if (welcome) {
        cog_dbus.dbus_message_unref(welcome);
        return connection;
    }
    close_connection(connection);
    return nullptr;
}

// Asks the session's screensaver to stay off, over a connection of its own, its answer left unread. Nothing where the
// session bus cannot be reached or the call cannot be sent.
static void inhibit_screensaver(void) {
    DBusConnection *connection = connect_to_session_bus();
    if (!connection) return;
    DBusMessage *inhibit = cog_dbus.dbus_message_new_method_call(SCREENSAVER_SERVICE, SCREENSAVER_PATH,
                                                                 SCREENSAVER_INTERFACE, "Inhibit");
    const char *application = program_invocation_short_name, *reason = inhibit_reason;
    dbus_uint32_t serial = 0;
    if (inhibit && cog_dbus.dbus_message_append_args(inhibit, DBUS_TYPE_STRING, &application, DBUS_TYPE_STRING,
                                                     &reason, DBUS_TYPE_INVALID))
        cog_dbus.dbus_connection_send(connection, inhibit, &serial);
    if (inhibit) cog_dbus.dbus_message_unref(inhibit);
    if (!serial) {
        close_connection(connection);
        return;
    }
    cog_dbus.dbus_connection_flush(connection);
    screensaver.connection = connection;
    screensaver.inhibit_call = serial;
}

// The cookie Inhibit answered, read from what the connection received without waiting: whether it has answered one.
static bool read_cookie(dbus_uint32_t *cookie) {
    bool answered = false;
    while (cog_dbus.dbus_connection_read_write(screensaver.connection, 0)) {
        DBusMessage *message = cog_dbus.dbus_connection_pop_message(screensaver.connection);
        if (!message) break;
        if (cog_dbus.dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_METHOD_RETURN &&
            cog_dbus.dbus_message_get_reply_serial(message) == screensaver.inhibit_call)
            answered = cog_dbus.dbus_message_get_args(message, nullptr, DBUS_TYPE_UINT32, cookie, DBUS_TYPE_INVALID);
        cog_dbus.dbus_message_unref(message);
    }
    return answered;
}

// Hands the inhibition back with UnInhibit, where Inhibit has answered its cookie, and closes the connection, which
// ends one not answered yet.
static void release_screensaver(void) {
    if (!screensaver.connection) return;
    dbus_uint32_t cookie;
    if (read_cookie(&cookie)) {
        DBusMessage *uninhibit = cog_dbus.dbus_message_new_method_call(SCREENSAVER_SERVICE, SCREENSAVER_PATH,
                                                                       SCREENSAVER_INTERFACE, "UnInhibit");
        if (uninhibit) {
            cog_dbus.dbus_message_append_args(uninhibit, DBUS_TYPE_UINT32, &cookie, DBUS_TYPE_INVALID);
            cog_dbus.dbus_message_set_no_reply(uninhibit, true);
            cog_dbus.dbus_connection_send(screensaver.connection, uninhibit, nullptr);
            cog_dbus.dbus_message_unref(uninhibit);
            cog_dbus.dbus_connection_flush(screensaver.connection);
        }
    }
    close_connection(screensaver.connection);
    screensaver.connection = nullptr;
}

void cog_system_keep_awake(bool awake) {
    if (awake == kept_awake) return;
    kept_awake = awake;
    if (awake)
        inhibit_screensaver();
    else
        release_screensaver();
    cog_x11_keep_awake(awake);
    cog_wayland_keep_awake(awake);
}

void cog_linux_screensaver_sync(void) {
    if (!screensaver.connection) return;
    DBusMessage *ping = cog_dbus.dbus_message_new_method_call(SCREENSAVER_SERVICE, "/", "org.freedesktop.DBus.Peer",
                                                              "Ping");
    if (!ping) return;
    DBusMessage *reply = cog_dbus.dbus_connection_send_with_reply_and_block(screensaver.connection, ping,
                                                                            cog_dbus_timeout_infinite, nullptr);
    cog_dbus.dbus_message_unref(ping);
    if (reply) cog_dbus.dbus_message_unref(reply);
}

void cog_system_vibrate(float, float) {}

// No low-memory warning is asked for on Linux.
void cog_system_poll_low_memory(void) {}
