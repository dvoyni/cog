// Linux's IME through IBus's input context over D-Bus, as SDL's IBus code and the Go engine's host talk to it, shared
// by X11 and Wayland (ibus.h; architecture.md, Input and Platform code). libdbus is loaded through dbus.h as text
// input first turns on, so a game links no D-Bus library.
//
// Nothing waits on the bus. A connection is opened without its authentication, which goes on as each frame reads and
// writes; Hello, then CreateInputContext, are queued behind it, and every answer is matched by its call's serial as a
// later frame reads it. Keys are held in a queue, in typing order, with what IBus sends for them: its CommitText,
// ForwardKeyEvent and preedit signals go before the first key still unanswered, since IBus sends what a key makes
// before it answers the key. The queue gives what is settled from its head, up to the first key still unanswered,
// unless that key has waited for cog_ibus_answer_timeout in the loop's time: then every held key goes through, the
// composition ends, and IBus counts as gone, its connection closed, until text input next turns on, so the caller
// types through Compose meanwhile. A failed lookup, an error answered to a key, and a lost connection do the same at
// once. A key is read only as it is given, so one IBus took never reads as pressed.
//
// Turning text input off with the focus sends FocusOut wanting an answer, and keeps the connection until it comes, or
// for the timeout, so that the preedit IBus commits as the focus goes is typed before the held keys go through and the
// connection closes.

#include "platform/builtin/linux/ibus.h"
#include "platform/builtin/linux/keyboard.h"
#include "platform/builtin/platform.h"
#include "core/api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The client name an input context is made with.
static const char client_name[] = "cog";

// A bus IBus may answer on, the name it makes input contexts under, and the interface it makes them through.
typedef struct ibus_candidate {
    char address[512];
    const char *service, *interface;
} ibus_candidate;

// What a held entry is: a key handed to ProcessKeyEvent, a key ForwardKeyEvent named, CommitText's text, or the
// preedit, as UpdatePreeditText or HidePreeditText leave it.
typedef enum held_kind { HELD_KEY, HELD_FORWARD, HELD_COMMIT, HELD_PREEDIT } held_kind;

typedef struct held_entry {
    held_kind kind;
    bool settled;          // a key's answer is known; a signal's at once
    bool consumed;         // a key's: IBus took it, so it types nothing
    dbus_uint32_t serial;  // a key's ProcessKeyEvent, 0 while unsent
    double held_at;        // a key's, by cog_hooks.clock
    uint32_t keysym;       // a key's and a forwarded key's
    uint32_t evdev_code;   // a key's and a forwarded key's
    uint32_t modifiers;    // a key's and a forwarded key's, IBus's, the release mask included
    char typed_text[16];   // a key's, typed in its state as it went down; "" for a release
    char *text;            // a commit's, or a preedit's, from core_api->alloc; NULL for a preedit's none
    uint32_t selection_start, selection_end; // a preedit's caret or range, in bytes
} held_entry;

static struct {
    cog_text_input kind; // text input's, COG_TEXT_INPUT_OFF while it is off
    bool gone; // IBus counts as gone until text input next turns on
    bool focused;

    ibus_candidate candidates[3]; // the session bus, IBUS_ADDRESS and the address file, from next_candidate on
    uint32_t candidate_count, next_candidate;

    DBusConnection *connection; // to the candidate looked at, or to IBus once found; NULL for none
    const char *service;        // the candidate's name on it
    dbus_uint32_t create_call;  // CreateInputContext's serial, 0 once answered
    char context_path[256];     // the input context's object, "" until made
    dbus_uint32_t closing_call; // the FocusOut text input's turning off sent, 0 while none is awaited
    double closing_at;          // by cog_hooks.clock, as it was sent

    bool caret_placed;          // the caret's rectangle, by which IBus places its candidates, is known
    bool caret_relative;        // to the window, else to the root window
    int32_t caret[4];           // its x, y, width and height in pixels

    bool preedit_shown; // a preedit IBus sent is the composition, so that IBus ends only its own

    held_entry *held; // from core_api->alloc, in typing order
    uint32_t held_count, held_capacity;
} ibus;

// ---- Where IBus is looked for

// Adds address, where it is given and fits, as a candidate.
static void add_candidate(const char *address, const char *service, const char *interface) {
    if (!address || !*address || ibus.candidate_count == sizeof ibus.candidates / sizeof *ibus.candidates) return;
    ibus_candidate *candidate = &ibus.candidates[ibus.candidate_count];
    if ((size_t)snprintf(candidate->address, sizeof candidate->address, "%s", address) >= sizeof candidate->address)
        return;
    candidate->service = service;
    candidate->interface = interface;
    ibus.candidate_count++;
}

// The machine's D-Bus id, as IBus reads it, into id: "machine-id" without one.
static void machine_id(char *id, size_t size) {
    static const char *const files[] = {"/var/lib/dbus/machine-id", "/etc/machine-id"};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        FILE *file = fopen(files[i], "r");
        if (!file) continue;
        if (!fgets(id, (int)size, file)) id[0] = '\0';
        fclose(file);
        id[strcspn(id, "\r\n")] = '\0';
        if (*id) return;
    }
    snprintf(id, size, "machine-id");
}

// Adds the IBUS_ADDRESS of the address file at path, where it holds one.
static void add_address_file(const char *path) {
    FILE *file = fopen(path, "r");
    if (!file) return;
    char line[600];
    static const char prefix[] = "IBUS_ADDRESS=";
    while (fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, prefix, sizeof prefix - 1) == 0) {
            add_candidate(line + sizeof prefix - 1, COG_IBUS_SERVICE, COG_IBUS_INTERFACE);
            break;
        }
    }
    fclose(file);
}

// The address file IBus writes under $XDG_CONFIG_HOME, else ~/.config, at ibus/bus/, named as IBus names it after the
// machine and the display: <machine id>-unix-<WAYLAND_DISPLAY> where that is set, else <machine id>-<host>-<number>
// from DISPLAY, "unix" for the host where it names none.
static void add_display_address_file(void) {
    char config[512];
    const char *config_home = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (config_home && *config_home)
        snprintf(config, sizeof config, "%s", config_home);
    else if (home && *home)
        snprintf(config, sizeof config, "%s/.config", home);
    else
        return;
    char id[128], path[1024];
    machine_id(id, sizeof id);
    const char *wayland = getenv("WAYLAND_DISPLAY"), *display = getenv("DISPLAY");
    if (wayland && *wayland) {
        snprintf(path, sizeof path, "%s/ibus/bus/%s-unix-%s", config, id, wayland);
    } else if (display && *display) {
        const char *colon = strrchr(display, ':');
        if (!colon) return;
        char host[256];
        snprintf(host, sizeof host, "%.*s", (int)(colon - display), display);
        int number = (int)strcspn(colon + 1, ".");
        snprintf(path, sizeof path, "%s/ibus/bus/%s-%s-%.*s", config, id, *host ? host : "unix", number, colon + 1);
    } else {
        return;
    }
    add_address_file(path);
}

// The places IBus is looked for, in order.
static void find_candidates(void) {
    ibus.candidate_count = ibus.next_candidate = 0;
    char session[512];
    cog_dbus_session_bus_address(session, sizeof session);
    add_candidate(session, COG_IBUS_PORTAL_SERVICE, COG_IBUS_PORTAL_INTERFACE);
    add_candidate(getenv("IBUS_ADDRESS"), COG_IBUS_SERVICE, COG_IBUS_INTERFACE);
    add_display_address_file();
}

// ---- Calls

// Sends message, a call of the input context's or the bus's, and lets it go: its serial, 0 where it could not be sent.
static dbus_uint32_t send_call(DBusMessage *message) {
    dbus_uint32_t serial = 0;
    if (message && !cog_dbus.dbus_connection_send(ibus.connection, message, &serial)) serial = 0;
    if (message) cog_dbus.dbus_message_unref(message);
    return serial;
}

// A call of the input context's member, with no answer wanted.
static void call_context(const char *member) {
    DBusMessage *message = cog_dbus.dbus_message_new_method_call(ibus.service, ibus.context_path,
                                                                 COG_IBUS_INPUT_CONTEXT_INTERFACE, member);
    if (message) cog_dbus.dbus_message_set_no_reply(message, true);
    send_call(message);
}

// The caret's rectangle sent to SetCursorLocationRelative or SetCursorLocation.
static void send_caret(void) {
    DBusMessage *message = cog_dbus.dbus_message_new_method_call(
        ibus.service, ibus.context_path, COG_IBUS_INPUT_CONTEXT_INTERFACE,
        ibus.caret_relative ? "SetCursorLocationRelative" : "SetCursorLocation");
    if (message) {
        int32_t *at = ibus.caret;
        cog_dbus.dbus_message_append_args(message, DBUS_TYPE_INT32, &at[0], DBUS_TYPE_INT32, &at[1], DBUS_TYPE_INT32,
                                          &at[2], DBUS_TYPE_INT32, &at[3], DBUS_TYPE_INVALID);
        cog_dbus.dbus_message_set_no_reply(message, true);
    }
    send_call(message);
}

// The kind's content type set on the input context's ContentType property, as IBusInputPurpose and IBusInputHints
// number them: a password's private too, so that the engine neither learns it nor suggests from it.
static void send_content_type(void) {
    static const uint32_t purposes[] = {
        [COG_TEXT_INPUT_TEXT] = 0,     // IBUS_INPUT_PURPOSE_FREE_FORM
        [COG_TEXT_INPUT_NUMBER] = 2,   // IBUS_INPUT_PURPOSE_DIGITS
        [COG_TEXT_INPUT_DECIMAL] = 3,  // IBUS_INPUT_PURPOSE_NUMBER
        [COG_TEXT_INPUT_EMAIL] = 6,    // IBUS_INPUT_PURPOSE_EMAIL
        [COG_TEXT_INPUT_URL] = 5,      // IBUS_INPUT_PURPOSE_URL
        [COG_TEXT_INPUT_PASSWORD] = 8, // IBUS_INPUT_PURPOSE_PASSWORD
    };
    uint32_t purpose = purposes[ibus.kind];
    uint32_t hints = ibus.kind == COG_TEXT_INPUT_PASSWORD ? cog_ibus_hint_private : 0;
    DBusMessage *message = cog_dbus.dbus_message_new_method_call(ibus.service, ibus.context_path,
                                                                 "org.freedesktop.DBus.Properties", "Set");
    if (message) {
        const char *interface = COG_IBUS_INPUT_CONTEXT_INTERFACE, *property = "ContentType";
        DBusMessageIter body, variant, content_type;
        cog_dbus.dbus_message_iter_init_append(message, &body);
        cog_dbus.dbus_message_iter_append_basic(&body, DBUS_TYPE_STRING, &interface);
        cog_dbus.dbus_message_iter_append_basic(&body, DBUS_TYPE_STRING, &property);
        cog_dbus.dbus_message_iter_open_container(&body, DBUS_TYPE_VARIANT, "(uu)", &variant);
        cog_dbus.dbus_message_iter_open_container(&variant, DBUS_TYPE_STRUCT, nullptr, &content_type);
        cog_dbus.dbus_message_iter_append_basic(&content_type, DBUS_TYPE_UINT32, &purpose);
        cog_dbus.dbus_message_iter_append_basic(&content_type, DBUS_TYPE_UINT32, &hints);
        cog_dbus.dbus_message_iter_close_container(&variant, &content_type);
        cog_dbus.dbus_message_iter_close_container(&body, &variant);
        cog_dbus.dbus_message_set_no_reply(message, true);
    }
    send_call(message);
}

// Hands the held key to ProcessKeyEvent, its answer found by the call's serial.
static void send_key(held_entry *entry) {
    DBusMessage *message = cog_dbus.dbus_message_new_method_call(ibus.service, ibus.context_path,
                                                                 COG_IBUS_INPUT_CONTEXT_INTERFACE, "ProcessKeyEvent");
    if (message)
        cog_dbus.dbus_message_append_args(message, DBUS_TYPE_UINT32, &entry->keysym, DBUS_TYPE_UINT32,
                                          &entry->evdev_code, DBUS_TYPE_UINT32, &entry->modifiers, DBUS_TYPE_INVALID);
    entry->serial = send_call(message);
}

// Closes the connection, forgetting the input context.
static void drop_connection(void) {
    if (ibus.connection) {
        cog_dbus.dbus_connection_close(ibus.connection);
        cog_dbus.dbus_connection_unref(ibus.connection);
    }
    ibus.connection = nullptr;
    ibus.service = nullptr;
    ibus.create_call = 0;
    ibus.closing_call = 0;
    ibus.context_path[0] = '\0';
}

static held_entry *insert_held(uint32_t at);

// Every held key settles, going through as IBus not answering it, the composition ends after them, and IBus counts as
// gone until text input next turns on, its connection closed.
static void give_up(void) {
    for (uint32_t i = 0; i < ibus.held_count; i++) ibus.held[i].settled = true;
    held_entry *ended = insert_held(ibus.held_count);
    ended->kind = HELD_PREEDIT;
    ended->settled = true;
    drop_connection();
    ibus.gone = ibus.kind != COG_TEXT_INPUT_OFF;
}

// Opens a connection to the next candidate, queuing Hello and CreateInputContext behind its authentication; with none
// left, gives up.
static void look_at_next_candidate(void) {
    drop_connection();
    while (ibus.next_candidate < ibus.candidate_count) {
        const ibus_candidate *candidate = &ibus.candidates[ibus.next_candidate++];
        ibus.connection = cog_dbus.dbus_connection_open_private(candidate->address, nullptr);
        if (!ibus.connection) continue;
        ibus.service = candidate->service;
        send_call(cog_dbus.dbus_message_new_method_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                        "org.freedesktop.DBus", "Hello"));
        DBusMessage *create =
            cog_dbus.dbus_message_new_method_call(candidate->service, COG_IBUS_PATH, candidate->interface,
                                                  "CreateInputContext");
        const char *name = client_name;
        if (create) cog_dbus.dbus_message_append_args(create, DBUS_TYPE_STRING, &name, DBUS_TYPE_INVALID);
        ibus.create_call = send_call(create);
        if (ibus.create_call) return;
        drop_connection();
    }
    give_up();
}

// The input context made at path: its signals matched, its capability and content type set, the focus given where the
// window has it, and the keys held meanwhile sent.
static void use_context(const char *path) {
    ibus.create_call = 0;
    snprintf(ibus.context_path, sizeof ibus.context_path, "%s", path);
    char rule[512];
    snprintf(rule, sizeof rule, "type='signal',interface='%s',path='%s'", COG_IBUS_INPUT_CONTEXT_INTERFACE, path);
    const char *rule_text = rule;
    DBusMessage *match = cog_dbus.dbus_message_new_method_call("org.freedesktop.DBus", "/org/freedesktop/DBus",
                                                               "org.freedesktop.DBus", "AddMatch");
    if (match) {
        cog_dbus.dbus_message_append_args(match, DBUS_TYPE_STRING, &rule_text, DBUS_TYPE_INVALID);
        cog_dbus.dbus_message_set_no_reply(match, true);
    }
    send_call(match);
    DBusMessage *capabilities =
        cog_dbus.dbus_message_new_method_call(ibus.service, path, COG_IBUS_INPUT_CONTEXT_INTERFACE, "SetCapabilities");
    if (capabilities) {
        uint32_t capability = cog_ibus_capability_preedit_text | cog_ibus_capability_focus;
        cog_dbus.dbus_message_append_args(capabilities, DBUS_TYPE_UINT32, &capability, DBUS_TYPE_INVALID);
        cog_dbus.dbus_message_set_no_reply(capabilities, true);
    }
    send_call(capabilities);
    send_content_type();
    if (ibus.caret_placed) send_caret();
    if (ibus.focused) call_context("FocusIn");
    for (uint32_t i = 0; i < ibus.held_count; i++)
        if (ibus.held[i].kind == HELD_KEY && !ibus.held[i].settled) send_key(&ibus.held[i]);
}

// ---- The queue

// A new entry in the queue at at, zeroed, the entries from there on moved after it.
static held_entry *insert_held(uint32_t at) {
    if (ibus.held_count == ibus.held_capacity) {
        ibus.held_capacity = ibus.held_capacity ? ibus.held_capacity * 2 : 16;
        ibus.held = core_api->realloc(ibus.held, ibus.held_capacity * sizeof *ibus.held);
    }
    memmove(&ibus.held[at + 1], &ibus.held[at], (ibus.held_count - at) * sizeof *ibus.held);
    ibus.held_count++;
    ibus.held[at] = (held_entry){};
    return &ibus.held[at];
}

// What a signal tells, settled, before the first key still unanswered.
static held_entry *insert_signal(held_kind kind) {
    uint32_t at = 0;
    while (at < ibus.held_count && ibus.held[at].settled) at++;
    held_entry *entry = insert_held(at);
    entry->kind = kind;
    entry->settled = true;
    return entry;
}

// The text keysym types: none with Control among IBus's modifiers, as Control's letters type control characters.
static void type_keysym(uint32_t keysym, uint32_t modifiers) {
    constexpr uint32_t control_mask = 1u << 2;
    char text[16];
    if (!(modifiers & control_mask) && cog_xkbcommon.xkb_keysym_to_utf8(keysym, text, sizeof text) > 0)
        cog_input_text(text);
}

// What a settled entry tells, given as input.
static void give_entry(const held_entry *entry) {
    switch (entry->kind) {
    case HELD_KEY: {
        bool down = !(entry->modifiers & cog_ibus_release_mask);
        if (entry->consumed && down) break;
        cog_input_key(cog_linux_key_of_evdev_code(entry->evdev_code), down);
        cog_input_text(entry->typed_text);
        break;
    }
    case HELD_FORWARD: {
        bool down = !(entry->modifiers & cog_ibus_release_mask);
        cog_input_key(cog_linux_key_of_evdev_code(entry->evdev_code), down);
        if (down) type_keysym(entry->keysym, entry->modifiers);
        break;
    }
    case HELD_COMMIT:
        cog_input_text(entry->text);
        core_api->free(entry->text);
        break;
    case HELD_PREEDIT:
        if (entry->text || ibus.preedit_shown)
            cog_input_composition(entry->text ? entry->text : "", entry->selection_start, entry->selection_end);
        ibus.preedit_shown = entry->text != nullptr;
        core_api->free(entry->text);
        break;
    }
}

// Gives what is settled from the queue's head, letting every key go through once the first unanswered one has waited
// for the timeout.
static void give_settled(void) {
    if (!ibus.held_count) return;
    uint32_t given = 0;
    double now = cog_hooks.clock();
    for (; given < ibus.held_count; given++) {
        if (!ibus.held[given].settled) {
            if (now - ibus.held[given].held_at < cog_ibus_answer_timeout) break;
            // Which moves the queue, as it adds the composition's end.
            give_up();
        }
        give_entry(&ibus.held[given]);
    }
    if (!given) return;
    memmove(ibus.held, &ibus.held[given], (ibus.held_count - given) * sizeof *ibus.held);
    ibus.held_count -= given;
}

// ---- What IBus sends

// The key whose ProcessKeyEvent serial answered, settled: consumed where IBus answered true.
static void settle_key(DBusMessage *message, dbus_uint32_t serial) {
    for (uint32_t i = 0; i < ibus.held_count; i++) {
        held_entry *entry = &ibus.held[i];
        if (entry->kind != HELD_KEY || entry->settled || entry->serial != serial) continue;
        if (cog_dbus.dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_ERROR) {
            // IBus went, or its input context with it.
            give_up();
            return;
        }
        dbus_bool_t handled = false;
        cog_dbus.dbus_message_get_args(message, nullptr, DBUS_TYPE_BOOLEAN, &handled, DBUS_TYPE_INVALID);
        entry->settled = true;
        entry->consumed = handled;
        return;
    }
}

// A call answered: CreateInputContext's, which gives the input context or sends the lookup on, or a key's.
static void read_answer(DBusMessage *message) {
    dbus_uint32_t serial = cog_dbus.dbus_message_get_reply_serial(message);
    if (serial && serial == ibus.closing_call) {
        // IBus has sent what the focus going made: what it committed is queued, and the rest goes through.
        give_up();
        return;
    }
    if (!serial || serial != ibus.create_call) {
        settle_key(message, serial);
        return;
    }
    const char *path = nullptr;
    if (cog_dbus.dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_METHOD_RETURN &&
        cog_dbus.dbus_message_get_args(message, nullptr, DBUS_TYPE_OBJECT_PATH, &path, DBUS_TYPE_INVALID) && path)
        use_context(path);
    else
        look_at_next_candidate();
}

// Enters at, a container of type, into inside: false where at is not one.
static bool enter(DBusMessageIter *at, int type, DBusMessageIter *inside) {
    if (cog_dbus.dbus_message_iter_get_arg_type(at) != type) return false;
    cog_dbus.dbus_message_iter_recurse(at, inside);
    return true;
}

// Moves at past count fields: false where it runs out.
static bool skip(DBusMessageIter *at, int count) {
    for (int i = 0; i < count; i++)
        if (!cog_dbus.dbus_message_iter_next(at)) return false;
    return true;
}

// The range the first background attribute of an IBusAttrList in a variant at list marks, in characters: an
// IBusAttrList is (sa{sv}av), its attributes the third field, each an IBusAttribute in a variant, (sa{sv}uuuu), its
// type, value, start and end from the third field. False where it marks none.
static bool background_range(DBusMessageIter *list, uint32_t *start, uint32_t *end) {
    DBusMessageIter variant, fields, attributes;
    if (!enter(list, DBUS_TYPE_VARIANT, &variant) || !enter(&variant, DBUS_TYPE_STRUCT, &fields) || !skip(&fields, 2) ||
        !enter(&fields, DBUS_TYPE_ARRAY, &attributes))
        return false;
    do {
        DBusMessageIter attribute_variant, attribute;
        if (!enter(&attributes, DBUS_TYPE_VARIANT, &attribute_variant) ||
            !enter(&attribute_variant, DBUS_TYPE_STRUCT, &attribute) || !skip(&attribute, 2))
            return false;
        uint32_t numbers[4]; // type, value, start and end
        for (int i = 0; i < 4; i++) {
            if (cog_dbus.dbus_message_iter_get_arg_type(&attribute) != DBUS_TYPE_UINT32) return false;
            cog_dbus.dbus_message_iter_get_basic(&attribute, &numbers[i]);
            cog_dbus.dbus_message_iter_next(&attribute);
        }
        if (numbers[0] == cog_ibus_attribute_background) {
            *start = numbers[2];
            *end = numbers[3];
            return true;
        }
    } while (cog_dbus.dbus_message_iter_next(&attributes));
    return false;
}

// An IBusText in a variant at at, (sa{sv}sv): its text, the third field, NULL where at is not one; and, where range is
// not NULL, whether its attributes, the fourth, mark a background range, put in start and end, in characters.
static const char *ibus_text(DBusMessageIter *at, bool *range, uint32_t *start, uint32_t *end) {
    DBusMessageIter variant, fields;
    if (!enter(at, DBUS_TYPE_VARIANT, &variant) || !enter(&variant, DBUS_TYPE_STRUCT, &fields) || !skip(&fields, 2) ||
        cog_dbus.dbus_message_iter_get_arg_type(&fields) != DBUS_TYPE_STRING)
        return nullptr;
    const char *text = nullptr;
    cog_dbus.dbus_message_iter_get_basic(&fields, &text);
    if (range) *range = skip(&fields, 1) && background_range(&fields, start, end);
    return text;
}

// The byte offset of the character at index characters in text, its end past the last.
static uint32_t byte_offset(const char *text, uint32_t characters) {
    const unsigned char *bytes = (const unsigned char *)text;
    uint32_t at = 0;
    for (; bytes[at] && characters; characters--)
        do at++;
        while ((bytes[at] & 0xC0) == 0x80);
    return at;
}

// The preedit UpdatePreeditText gives, (vub), an IBusText, its caret in characters and whether it is visible, queued
// as the composition: its range the first background attribute's, else the caret; none where it is not visible.
static void read_preedit(DBusMessage *message) {
    DBusMessageIter arguments;
    if (!cog_dbus.dbus_message_iter_init(message, &arguments)) return;
    bool ranged = false;
    uint32_t start = 0, end = 0, caret = 0;
    dbus_bool_t visible = false;
    const char *text = ibus_text(&arguments, &ranged, &start, &end);
    if (!text || !skip(&arguments, 1) || cog_dbus.dbus_message_iter_get_arg_type(&arguments) != DBUS_TYPE_UINT32)
        return;
    cog_dbus.dbus_message_iter_get_basic(&arguments, &caret);
    if (skip(&arguments, 1) && cog_dbus.dbus_message_iter_get_arg_type(&arguments) == DBUS_TYPE_BOOLEAN)
        cog_dbus.dbus_message_iter_get_basic(&arguments, &visible);
    held_entry *entry = insert_signal(HELD_PREEDIT);
    if (!visible || !*text) return;
    if (!ranged) start = end = caret;
    size_t size = strlen(text) + 1;
    entry->text = core_api->alloc(size);
    memcpy(entry->text, text, size);
    entry->selection_start = byte_offset(text, start);
    entry->selection_end = byte_offset(text, end);
}

// The input context's signals: CommitText, ForwardKeyEvent and the preedit's, queued; the rest ignored.
static void read_signal(DBusMessage *message) {
    if (!ibus.context_path[0] || !cog_dbus.dbus_message_has_path(message, ibus.context_path)) return;
    if (cog_dbus.dbus_message_is_signal(message, COG_IBUS_INPUT_CONTEXT_INTERFACE, "CommitText")) {
        DBusMessageIter arguments;
        const char *text =
            cog_dbus.dbus_message_iter_init(message, &arguments) ? ibus_text(&arguments, nullptr, nullptr, nullptr)
                                                                 : nullptr;
        if (!text) return;
        size_t size = strlen(text) + 1;
        held_entry *entry = insert_signal(HELD_COMMIT);
        entry->text = core_api->alloc(size);
        memcpy(entry->text, text, size);
    } else if (cog_dbus.dbus_message_is_signal(message, COG_IBUS_INPUT_CONTEXT_INTERFACE, "UpdatePreeditText")) {
        read_preedit(message);
    } else if (cog_dbus.dbus_message_is_signal(message, COG_IBUS_INPUT_CONTEXT_INTERFACE, "HidePreeditText")) {
        insert_signal(HELD_PREEDIT);
    } else if (cog_dbus.dbus_message_is_signal(message, COG_IBUS_INPUT_CONTEXT_INTERFACE, "ForwardKeyEvent")) {
        uint32_t keysym, code, modifiers;
        if (!cog_dbus.dbus_message_get_args(message, nullptr, DBUS_TYPE_UINT32, &keysym, DBUS_TYPE_UINT32, &code,
                                            DBUS_TYPE_UINT32, &modifiers, DBUS_TYPE_INVALID))
            return;
        held_entry *entry = insert_signal(HELD_FORWARD);
        entry->keysym = keysym;
        entry->evdev_code = code;
        entry->modifiers = modifiers;
    }
}

// Reads what the connection received, without waiting: false once it is lost.
static bool receive_messages(void) {
    while (ibus.connection) {
        bool connected = cog_dbus.dbus_connection_read_write(ibus.connection, 0);
        DBusMessage *message = cog_dbus.dbus_connection_pop_message(ibus.connection);
        if (!message) return connected;
        switch (cog_dbus.dbus_message_get_type(message)) {
        case DBUS_MESSAGE_TYPE_METHOD_RETURN:
        case DBUS_MESSAGE_TYPE_ERROR: read_answer(message); break;
        case DBUS_MESSAGE_TYPE_SIGNAL: read_signal(message); break;
        default: break;
        }
        cog_dbus.dbus_message_unref(message);
    }
    return true;
}

// The connection lost: the next candidate looked at where IBus was being looked up, else IBus gone.
static void lose_connection(void) {
    if (ibus.create_call)
        look_at_next_candidate();
    else
        give_up();
}

// ---- ibus.h

// Lets IBus go at once: what it sent is read, every held key goes through, and the composition ends.
static void close_now(void) {
    if (ibus.connection) receive_messages();
    give_up();
    give_settled();
}

void cog_ibus_turn_on(cog_text_input kind) {
    if (ibus.kind != COG_TEXT_INPUT_OFF) {
        if (kind == ibus.kind) return;
        ibus.kind = kind;
        if (ibus.context_path[0]) send_content_type();
        return;
    }
    if (ibus.closing_call) close_now();
    ibus.kind = kind;
    ibus.gone = false;
    if (!cog_dbus_load() || cog_xkbcommon_load()) {
        give_up();
        return;
    }
    find_candidates();
    look_at_next_candidate();
}

void cog_ibus_turn_off(void) {
    if (ibus.kind == COG_TEXT_INPUT_OFF) return;
    ibus.kind = COG_TEXT_INPUT_OFF;
    ibus.gone = false;
    if (ibus.context_path[0] && ibus.focused) {
        // Answered once IBus has committed or cleared the preedit.
        ibus.closing_call = send_call(cog_dbus.dbus_message_new_method_call(
            ibus.service, ibus.context_path, COG_IBUS_INPUT_CONTEXT_INTERFACE, "FocusOut"));
        ibus.closing_at = cog_hooks.clock();
        if (ibus.closing_call) return;
    }
    close_now();
}

void cog_ibus_set_focus(bool focused) {
    if (focused == ibus.focused) return;
    ibus.focused = focused;
    if (ibus.context_path[0] && ibus.kind != COG_TEXT_INPUT_OFF) call_context(focused ? "FocusIn" : "FocusOut");
}

void cog_ibus_place_candidates(int32_t x, int32_t y, int32_t w, int32_t h, bool relative) {
    int32_t *at = ibus.caret;
    if (ibus.caret_placed && ibus.caret_relative == relative && at[0] == x && at[1] == y && at[2] == w &&
        at[3] == h)
        return;
    ibus.caret_placed = true;
    ibus.caret_relative = relative;
    at[0] = x, at[1] = y, at[2] = w, at[3] = h;
    if (ibus.context_path[0] && ibus.kind != COG_TEXT_INPUT_OFF) send_caret();
}

bool cog_ibus_hold_key(struct xkb_state *state, xkb_keycode_t keycode, bool down) {
    if ((ibus.kind == COG_TEXT_INPUT_OFF && !ibus.closing_call) || ibus.gone) return false;
    held_entry *entry = insert_held(ibus.held_count);
    entry->kind = HELD_KEY;
    entry->held_at = cog_hooks.clock();
    entry->keysym = cog_xkbcommon.xkb_state_key_get_one_sym(state, keycode);
    entry->evdev_code = keycode - cog_linux_xkb_keycode_offset;
    // The first eight modifiers are the core ones, as X11 numbers them, which IBus takes.
    entry->modifiers = (cog_xkbcommon.xkb_state_serialize_mods(state, XKB_STATE_MODS_EFFECTIVE) & 0xFF) |
                       (down ? 0 : cog_ibus_release_mask);
    // Held while IBus answers text input's turning off, never sent, and typing nothing.
    if (down && ibus.kind != COG_TEXT_INPUT_OFF)
        cog_xkbcommon.xkb_state_key_get_utf8(state, keycode, entry->typed_text, sizeof entry->typed_text);
    if (ibus.context_path[0] && !ibus.closing_call) send_key(entry);
    return true;
}

bool cog_ibus_is_gone(void) {
    return ibus.gone;
}

void cog_ibus_read(void) {
    if (ibus.connection && !receive_messages()) lose_connection();
    if (ibus.closing_call && cog_hooks.clock() - ibus.closing_at >= cog_ibus_answer_timeout) give_up();
    give_settled();
}

bool cog_ibus_awaiting(void) {
    if (ibus.create_call || ibus.closing_call) return true;
    for (uint32_t i = 0; i < ibus.held_count; i++)
        if (ibus.held[i].kind == HELD_KEY && !ibus.held[i].settled) return true;
    return false;
}

void cog_ibus_sync(void) {
    if (!ibus.connection) return;
    DBusMessage *ping =
        cog_dbus.dbus_message_new_method_call(ibus.service, "/", "org.freedesktop.DBus.Peer", "Ping");
    if (!ping) return;
    DBusMessage *reply =
        cog_dbus.dbus_connection_send_with_reply_and_block(ibus.connection, ping, cog_dbus_timeout_infinite, nullptr);
    cog_dbus.dbus_message_unref(ping);
    if (reply) cog_dbus.dbus_message_unref(reply);
}
