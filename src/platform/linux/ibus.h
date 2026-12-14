// Linux's IME: IBus's input context over D-Bus, through libdbus-1.so.3 loaded at run time, which Fcitx 5 serves too,
// shared by X11 and Wayland (architecture.md, Input and Platform code). All of it is the main thread's, and none of it
// waits on the bus: what is sent is answered at a later frame, read as the frame reads its window's events.

#ifndef COG_PLATFORM_LINUX_IBUS_H
#define COG_PLATFORM_LINUX_IBUS_H

#include <xkbcommon/xkbcommon.h>

#include <stdint.h>

// libdbus's types, constants and functions cog calls, as dbus-1.0's headers 1.16 declare them, which cog does not
// vendor; a ticket that calls another function declares it here and adds it to ibus.c's table. Every error is passed
// as NULL, which libdbus takes for "not wanted".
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

// A blocking call's timeout that never passes: for tests alone.
constexpr int cog_dbus_timeout_infinite = 0x7fffffff;

DBusConnection *dbus_connection_open_private(const char *address, DBusError *error);
void dbus_connection_close(DBusConnection *connection);
void dbus_connection_unref(DBusConnection *connection);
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

// IBus's names, objects and interfaces: its portal's on the session bus, and its own on its own bus.
#define COG_IBUS_PORTAL_SERVICE "org.freedesktop.portal.IBus"
#define COG_IBUS_PORTAL_INTERFACE "org.freedesktop.IBus.Portal"
#define COG_IBUS_SERVICE "org.freedesktop.IBus"
#define COG_IBUS_INTERFACE "org.freedesktop.IBus"
#define COG_IBUS_PATH "/org/freedesktop/IBus"
#define COG_IBUS_INPUT_CONTEXT_INTERFACE "org.freedesktop.IBus.InputContext"

// IBUS_RELEASE_MASK, set in a key's modifiers for a release; and IBUS_CAP_FOCUS, the one capability an input context
// is given, IBUS_CAP_PREEDIT_TEXT left off so that IBus draws its own preedit.
constexpr uint32_t cog_ibus_release_mask = 1u << 30;
constexpr uint32_t cog_ibus_capability_focus = 1u << 3;

// How long, in the loop's time, a key IBus holds waits for its answer before it goes through, and IBus counts as gone
// until text input next turns on.
constexpr double cog_ibus_answer_timeout = 0.2;

// Text input turned on: looks IBus up again, as its clients find it: its portal on the session bus, then IBUS_ADDRESS,
// then the address file named after the machine and the display, an input context made on the first that answers.
// Until then, and while it answers, keys are held.
void cog_ibus_turn_on(void);

// Text input turned off: what IBus has answered is read, the keys still held go through, and the input context is
// let go with its connection, so that the next turn_on looks IBus up again.
void cog_ibus_turn_off(void);

// The window's focus, which the input context follows: FocusIn while it has it, FocusOut once it goes.
void cog_ibus_set_focus(bool focused);

// Hands IBus the key of keycode in state, going down or up, while text input is on: its keysym, its evdev code and its
// modifiers go to ProcessKeyEvent, and the key is held, with the text it types in state, until IBus answers or the
// timeout passes. False, holding nothing, while text input is off or IBus counts as gone: the caller types the key
// through Compose.
bool cog_ibus_hold_key(struct xkb_state *state, xkb_keycode_t keycode, bool down);

// Whether IBus counts as gone while text input is on, as after a lookup that found nothing or a key it left
// unanswered: the caller types through what comes after IBus meanwhile, such as Wayland's text-input-v3. False while
// IBus is looked up, while it answers, and while text input is off.
bool cog_ibus_is_gone(void);

// Each frame, after its window's events: reads what IBus sent without waiting, goes on looking it up, and gives what
// is settled, in typing order, as text and keys: a key IBus passed over types its text, CommitText commits its text,
// and ForwardKeyEvent reports the key it names with the text its keysym types. A key unanswered for the timeout lets
// every held key go through, and IBus counts as gone until text input next turns on.
void cog_ibus_read(void);

// For tests: whether an answer is awaited, of the lookup or of a key sent; and, where IBus is being looked up or is
// found, sends what is queued and waits for a ping's answer from the name looked up, so that everything that name sent
// before it has been received, for the next cog_ibus_read to take.
bool cog_ibus_awaiting(void);
void cog_ibus_sync(void);

#endif // COG_PLATFORM_LINUX_IBUS_H
