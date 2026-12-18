// Linux's D-Bus client: libdbus-1.so.3, loaded at run time so a game links no D-Bus library (architecture.md,
// Platform code), and the session bus's address. IBus's input context (ibus.c) and the session's screensaver
// (device.c) talk through it, each over a private connection of its own. All of it is the main thread's.

#ifndef COG_PLATFORM_LINUX_DBUS_H
#define COG_PLATFORM_LINUX_DBUS_H

#include <stddef.h>
#include <stdint.h>

// libdbus's types, constants and functions cog calls, as dbus-1.0's headers 1.16 declare them, which cog does not
// vendor; a ticket that calls another function declares it here and adds it to COG_DBUS_FUNCTIONS. Every error is
// passed as NULL, which libdbus takes for "not wanted".
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;
typedef struct DBusError DBusError;
typedef uint32_t dbus_bool_t;
typedef uint32_t dbus_uint32_t;

// libdbus's iterator, which its callers allocate: as large as its own and as aligned, 72 bytes on 64-bit Linux.
typedef struct DBusMessageIter {
    void *storage[16];
} DBusMessageIter;

enum {
    DBUS_TYPE_INVALID = 0,
    DBUS_TYPE_BOOLEAN = 'b',
    DBUS_TYPE_INT32 = 'i',
    DBUS_TYPE_UINT32 = 'u',
    DBUS_TYPE_STRING = 's',
    DBUS_TYPE_OBJECT_PATH = 'o',
    DBUS_TYPE_ARRAY = 'a',
    DBUS_TYPE_VARIANT = 'v',
    DBUS_TYPE_STRUCT = 'r',
};

enum {
    DBUS_MESSAGE_TYPE_METHOD_CALL = 1,
    DBUS_MESSAGE_TYPE_METHOD_RETURN = 2,
    DBUS_MESSAGE_TYPE_ERROR = 3,
    DBUS_MESSAGE_TYPE_SIGNAL = 4,
};

// A blocking call's timeouts: libdbus's default, 25 seconds; and one that never passes, for tests alone.
constexpr int cog_dbus_timeout_default = -1;
constexpr int cog_dbus_timeout_infinite = 0x7fffffff;

DBusConnection *dbus_connection_open_private(const char *address, DBusError *error);
void dbus_connection_close(DBusConnection *connection);
void dbus_connection_unref(DBusConnection *connection);
void dbus_connection_flush(DBusConnection *connection);
dbus_bool_t dbus_connection_read_write(DBusConnection *connection, int timeout_milliseconds);
DBusMessage *dbus_connection_pop_message(DBusConnection *connection);
dbus_bool_t dbus_connection_send(DBusConnection *connection, DBusMessage *message, dbus_uint32_t *serial);
DBusMessage *dbus_connection_send_with_reply_and_block(DBusConnection *connection, DBusMessage *message,
                                                       int timeout_milliseconds, DBusError *error);
DBusMessage *dbus_message_new_method_call(const char *destination, const char *path, const char *interface,
                                          const char *method);
dbus_bool_t dbus_message_append_args(DBusMessage *message, int first_arg_type, ...);
void dbus_message_set_no_reply(DBusMessage *message, dbus_bool_t no_reply);
void dbus_message_unref(DBusMessage *message);
int dbus_message_get_type(DBusMessage *message);
dbus_uint32_t dbus_message_get_reply_serial(DBusMessage *message);
dbus_bool_t dbus_message_is_signal(DBusMessage *message, const char *interface, const char *signal_name);
dbus_bool_t dbus_message_has_path(DBusMessage *message, const char *path);
dbus_bool_t dbus_message_get_args(DBusMessage *message, DBusError *error, int first_arg_type, ...);
dbus_bool_t dbus_message_iter_init(DBusMessage *message, DBusMessageIter *iter);
int dbus_message_iter_get_arg_type(DBusMessageIter *iter);
void dbus_message_iter_recurse(DBusMessageIter *iter, DBusMessageIter *sub);
dbus_bool_t dbus_message_iter_next(DBusMessageIter *iter);
void dbus_message_iter_get_basic(DBusMessageIter *iter, void *value);
void dbus_message_iter_init_append(DBusMessage *message, DBusMessageIter *iter);
dbus_bool_t dbus_message_iter_open_container(DBusMessageIter *iter, int type, const char *contained_signature,
                                             DBusMessageIter *sub);
dbus_bool_t dbus_message_iter_close_container(DBusMessageIter *iter, DBusMessageIter *sub);
dbus_bool_t dbus_message_iter_append_basic(DBusMessageIter *iter, int type, const void *value);

#define COG_DBUS_FUNCTIONS(X)                                                                                          \
    X(dbus_connection_close)                                                                                           \
    X(dbus_connection_flush)                                                                                           \
    X(dbus_connection_open_private)                                                                                    \
    X(dbus_connection_pop_message)                                                                                     \
    X(dbus_connection_read_write)                                                                                      \
    X(dbus_connection_send)                                                                                            \
    X(dbus_connection_send_with_reply_and_block)                                                                       \
    X(dbus_connection_unref)                                                                                           \
    X(dbus_message_append_args)                                                                                        \
    X(dbus_message_get_args)                                                                                           \
    X(dbus_message_get_reply_serial)                                                                                   \
    X(dbus_message_get_type)                                                                                           \
    X(dbus_message_has_path)                                                                                           \
    X(dbus_message_is_signal)                                                                                          \
    X(dbus_message_iter_append_basic)                                                                                  \
    X(dbus_message_iter_close_container)                                                                               \
    X(dbus_message_iter_get_arg_type)                                                                                  \
    X(dbus_message_iter_get_basic)                                                                                     \
    X(dbus_message_iter_init)                                                                                          \
    X(dbus_message_iter_init_append)                                                                                   \
    X(dbus_message_iter_next)                                                                                          \
    X(dbus_message_iter_open_container)                                                                                \
    X(dbus_message_iter_recurse)                                                                                       \
    X(dbus_message_new_method_call)                                                                                    \
    X(dbus_message_set_no_reply)                                                                                       \
    X(dbus_message_unref)

#define COG_DBUS_FIELD(name) typeof(name) *name;
typedef struct cog_dbus_functions {
    COG_DBUS_FUNCTIONS(COG_DBUS_FIELD)
} cog_dbus_functions;
#undef COG_DBUS_FIELD

// The table, filled by cog_dbus_load.
extern cog_dbus_functions cog_dbus;

// Loads libdbus-1.so.3 into cog_dbus, once: whether it could, the same each time it is called again.
bool cog_dbus_load(void);

// The session bus's address: DBUS_SESSION_BUS_ADDRESS, else the socket $XDG_RUNTIME_DIR/bus where it is there, as
// libdbus finds it, into address; "" for none.
void cog_dbus_session_bus_address(char *address, size_t size);

#endif // COG_PLATFORM_LINUX_DBUS_H
