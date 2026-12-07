package input

import "github.com/dvoyni/cog/plugins/platform"

// KeyEvent is published when a Key is pressed, repeats or is released, while
// Window has focus. Losing focus releases every held key of the keyboard and
// mouse, each with its own KeyEvent, which follow platform's FocusEvent, and so
// does the focused window going away, but for a key an agent pressed through
// input_send, which stays held until the agent, or the player, releases it.
//
// A gamepad button carries its Gamepad, and no modifiers, label or position. It
// is released when its gamepad disconnects, and when no window has the focus,
// naming the one that had it. In a run with no window it names the zero Window.
// KeyGamepadOK and KeyGamepadCancel follow the KeyEvent of the button that means
// them, and the keyboard gamepad's buttons that of the key mapped to them, whose
// release releases them too.
type KeyEvent struct {
	Window platform.Window
	// Gamepad is the one whose button Key is, zero for a key of the keyboard
	// and mouse.
	Gamepad Gamepad
	Key     Key
	// Pressed is false for a release.
	Pressed bool
	// MadeUp is whether a release is one input makes up, its source having reported
	// none: a key's as the focus is lost or the focused window goes away, a gamepad
	// button's as the gamepad disconnects or no window has the focus, and a keyboard
	// gamepad button's as its key's is made up, or as the key is no longer mapped to
	// it or held off by typing. The player may still hold it down, so what acts as a
	// key is let go of, as a click does, does not act on this one.
	MadeUp bool
	// Repeat is a press the operating system repeats while the key stays
	// held.
	Repeat    bool
	Modifiers Modifiers
	// Position is the pointer's, in Window's window space, for a mouse
	// button, one hidden through HiddenPointers included: whoever hit-tests it
	// asks State.IsPointerInside first.
	Position platform.Point
	// PointerKind is what pressed or released a mouse button: touch for a
	// finger mouse's. A key of the keyboard or a gamepad has the zero one.
	PointerKind PointerKind
	// Label is the character the layout prints on Key, as State.Label
	// answered it when the change was folded, so a handler needs no lock.
	Label rune
}

// TextEvent is published for one character the user typed in Window, after
// the layout, dead keys and the input method, in order with the KeyEvents.
// Text is not keys: a text field reads TextEvents, gameplay and shortcuts
// KeyEvents. The user types text while a text field is edited in Window, as
// EditedTextFields holds it: a source may keep the system's text input off
// otherwise, as platformnative's does, so a game that reads text with no ui
// writes EditedTextFields itself.
type TextEvent struct {
	Window platform.Window
	Char   rune
}

// LayoutChangedEvent is published when the keyboard layout changes, once
// State holds the new key labels, and when it becomes known after they were
// first read, as on Wayland once a window opens. It names no window: the
// keyboard is global.
type LayoutChangedEvent struct{}

// PointerMoveEvent is published once per ProcessInput run for each Window the
// pointer moved in: the moves of the run coalesce into one, in the place of
// the last. Window is the one under the pointer, or the one that captured it
// during a drag, where Position may lie outside it.
type PointerMoveEvent struct {
	Window platform.Window
	// Position is the pointer's last in the run, in Window's window space.
	Position platform.Point
	// Delta is the run's moves summed, in window space.
	Delta platform.Point
	// PointerKind is what moved the pointer: touch for a finger mouse.
	PointerKind PointerKind
}

// ScrollEvent is published when the user scrolls over Window, the one under
// the pointer, one hidden through HiddenPointers included: whoever hit-tests
// it asks State.IsPointerInside first.
type ScrollEvent struct {
	Window platform.Window
	// Delta is the amount scrolled: positive X scrolls right, positive Y
	// down.
	Delta platform.Point
	// Lines is true when Delta counts lines, as a wheel's notches do, and
	// false when it counts window-space points, as a touchpad's do.
	Lines bool
	// Position is where the pointer was as the user scrolled, in Window's window
	// space.
	Position platform.Point
	// Modifiers are those in force as the user scrolled, as the system tells
	// them: with Window not focused too, though it may then not tell of all.
	Modifiers Modifiers
}

// PointerEnterEvent is published when the pointer comes over Window, or is
// shown over it after HiddenPointers hid it, or, for a finger mouse, as its
// finger goes down, or the finger mouse is turned off with the mouse over
// Window.
type PointerEnterEvent struct {
	Window platform.Window
	// PointerKind is what brought the pointer in: touch for a finger mouse.
	PointerKind PointerKind
}

// PointerLeaveEvent is published when the pointer leaves Window, or
// HiddenPointers hides it there, or, for a finger mouse, as its finger lifts,
// or the finger mouse is turned on with the finger up.
type PointerLeaveEvent struct {
	Window platform.Window
}

// GamepadConnectedEvent is published when a gamepad connects, on the first
// ProcessInput run for one already plugged in. Gamepad names this connection
// alone.
type GamepadConnectedEvent struct {
	Gamepad Gamepad
	// Type is what is printed on its buttons.
	Type GamepadType
}

// GamepadDisconnectedEvent is published when a gamepad disconnects, after the
// KeyEvents releasing the buttons it held. Gamepad names nothing any more.
type GamepadDisconnectedEvent struct {
	Gamepad Gamepad
}
