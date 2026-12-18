// Linux's IME: IBus's input context over D-Bus, through dbus.h's libdbus loaded at run time, which Fcitx 5 serves too,
// shared by X11 and Wayland (architecture.md, Input and Platform code). All of it is the main thread's, and none of it
// waits on the bus: what is sent is answered at a later frame, read as the frame reads its window's events.

#ifndef COG_PLATFORM_LINUX_IBUS_H
#define COG_PLATFORM_LINUX_IBUS_H

#include "platform/linux/dbus.h"
#include "cog.h"

#include <xkbcommon/xkbcommon.h>

#include <stdint.h>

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

// IBUS_INPUT_HINT_PRIVATE, among the hints of an input context's content type: a password's.
constexpr uint32_t cog_ibus_hint_private = 1u << 11;

// How long, in the loop's time, a key IBus holds waits for its answer before it goes through, and IBus counts as gone
// until text input next turns on.
constexpr double cog_ibus_answer_timeout = 0.2;

// Text input turned on of kind: looks IBus up again, as its clients find it: its portal on the session bus, then
// IBUS_ADDRESS, then the address file named after the machine and the display, an input context made on the first that
// answers, with the kind's content type. Until then, and while it answers, keys are held. Turned to another kind while
// on, it sets the input context's content type, once there is one.
void cog_ibus_turn_on(cog_text_input kind);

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
