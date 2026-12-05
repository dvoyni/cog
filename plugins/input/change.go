package input

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
)

// ChangeKind says what a Change reports.
type ChangeKind uint8

const (
	// ChangeKey reports a key pressed or released in the focused window, or a
	// mouse button in the one under the pointer: Key, Pressed, Modifiers, and
	// Position for a mouse button. A press of a keyboard key already held is
	// a repeat, as input tells from the keys held.
	ChangeKey ChangeKind = iota + 1
	// ChangeText reports one character typed in the focused window: Char.
	ChangeText
	// ChangeFocus reports that a window gained or lost the keyboard focus:
	// Focused. It is reported in order with the key changes, so a loss
	// releases the keys that went down before it. It publishes no event of
	// its own: platform publishes FocusEvent.
	ChangeFocus
	// ChangePointerMove reports the pointer at Position in the window under
	// it, or in the one that captured it during a drag, and the mouse's
	// motion, PointerDelta. input takes the motion from the positions, but
	// while the window's effective cursor mode is platform.CursorModeLocked,
	// where it keeps the position and takes PointerDelta.
	ChangePointerMove
	// ChangeScroll reports a scroll over the window under the pointer, which
	// need not have the focus: ScrollDelta, ScrollLines, Position and Modifiers.
	// It moves no pointer.
	ChangeScroll
	// ChangePointerEnter reports the pointer come over a window, at Position.
	ChangePointerEnter
	// ChangePointerLeave reports the pointer gone from a window. Touch's,
	// while KeyMouseLeft is held as touch, is a cancelled touch: input makes
	// up the release first.
	ChangePointerLeave
	// ChangeLayout reports that the keyboard layout changed. It names no
	// Window: the keyboard is global. input asks the KeyboardMouseSocket for
	// the new labels as it folds it.
	ChangeLayout

	// The kinds from here on are the GamepadSocket's, those before the
	// KeyboardMouseSocket's.

	// ChangeGamepadConnected reports a gamepad connected in Slot: GamepadType.
	// It disconnects the one connected there before, if any.
	ChangeGamepadConnected
	// ChangeGamepadDisconnected reports the gamepad in Slot disconnected. input
	// releases its buttons first.
	ChangeGamepadDisconnected
	// ChangeGamepadButton reports a button of the gamepad in Slot pressed or
	// released: Key and Pressed. A press of one held is dropped: no gamepad
	// button repeats. It never names KeyGamepadOK or KeyGamepadCancel: input
	// presses them with the button that means them.
	ChangeGamepadButton
	// ChangeGamepadAxis reports where an axis of the gamepad in Slot is: Axis
	// and AxisValue. It publishes no event.
	ChangeGamepadAxis
)

// Change is one raw change a socket reports, which ProcessInput folds into
// the State and publishes as an event. It is pointer-free. The kinds named for a
// gamepad are the GamepadSocket's and the others the KeyboardMouseSocket's; one
// from the other socket panics.
//
// Every change of the KeyboardMouseSocket's but ChangeLayout names a Window. One
// naming a window platform's window state does not know is dropped, since the
// window may have closed meanwhile, except that a loss of the focus still
// releases the keys held. A key change names one of the keyboard's and mouse's
// Keys; any other panics.
//
// Every change of the GamepadSocket's names a Slot, and no Window: input takes
// the focused one. One naming a slot with no gamepad connected, but for the
// connection, is dropped. A button, axis or type that is none panics, and so do
// KeyGamepadOK, KeyGamepadCancel and GamepadTypeKeyboard, which are input's own.
type Change struct {
	Kind   ChangeKind
	Window platform.Window
	// Key, Pressed, Modifiers and Position are a ChangeKey's, as KeyEvent
	// carries them. Position and Modifiers are also a ChangeScroll's, as
	// ScrollEvent carries them, and Position a ChangePointerMove's and a
	// ChangePointerEnter's, in window space.
	Key       Key
	Pressed   bool
	Modifiers Modifiers
	Position  platform.Point
	// ScrollDelta and ScrollLines are a ChangeScroll's, as ScrollEvent's
	// Delta and Lines.
	ScrollDelta platform.Point
	ScrollLines bool
	// PointerDelta is a ChangePointerMove's motion in window space, as the
	// mouse reports it, which a locked window moves by.
	PointerDelta platform.Point
	// PointerKind is what drives a pointer change and a mouse button's
	// ChangeKey: a mouse, the zero one, or touch. A touch is reported as the
	// pointer's ChangePointerEnter where it touches and KeyMouseLeft's press,
	// its moves, and as it lifts the release and a ChangePointerLeave, each
	// of PointerKindTouch; a cancelled one is its leave alone. input
	// publishes a touch's enter and leave with its press and release, the
	// source's own only placing the pointer, and makes a finger mouse's
	// changes touch as it folds them.
	PointerKind PointerKind
	// repeat and label are a ChangeKey's, which input takes from the State's
	// held keys and labels as it folds it.
	repeat bool
	label  rune
	// madeUp is whether a ChangeKey is a release that input made up.
	madeUp bool
	// agent is whether a ChangeKey is the agent's, which carries the modifiers
	// of the keys held once it is folded, and whose press makes the key the
	// agent's. No event carries it.
	agent bool
	// Char is a ChangeText's character.
	Char rune
	// Focused is a ChangeFocus's: false when the focus is lost.
	Focused bool
	// Slot is every gamepad change's, and GamepadType a
	// ChangeGamepadConnected's.
	Slot        int
	GamepadType GamepadType
	// Axis and AxisValue are a ChangeGamepadAxis's, as State.GamepadAxis
	// answers them.
	Axis      GamepadAxis
	AxisValue float32
	// gamepad is the one connected in Slot, which input gives the events of a
	// gamepad.
	gamepad Gamepad
}

// check panics over a change of the other socket's kinds, fromGamepads telling
// which reported it, and over one that names no key, axis or type of its kind.
func (c *Change) check(fromGamepads bool) {
	switch {
	case fromGamepads != (c.Kind >= ChangeGamepadConnected):
		panic(fmt.Sprintf("input: a change of kind %d is not its socket's to report", c.Kind))
	case c.Kind == ChangeKey && (!c.Key.isValid() || c.Key.IsGamepadButton()):
		panic(fmt.Sprintf("input: a change names %v, which is no key of the keyboard or mouse", c.Key))
	case c.Kind == ChangeGamepadButton && (c.Key == KeyGamepadOK || c.Key == KeyGamepadCancel):
		panic(fmt.Sprintf("input: a change names %v, which follows the button that means it", c.Key))
	case c.Kind == ChangeGamepadButton && !c.Key.IsGamepadButton():
		panic(fmt.Sprintf("input: a change names %v, which is no gamepad button", c.Key))
	case c.Kind == ChangeGamepadAxis && !c.Axis.isValid():
		panic(fmt.Sprintf("input: a change names axis %d, which no gamepad has", c.Axis))
	case c.Kind == ChangeGamepadConnected && c.GamepadType == GamepadTypeKeyboard:
		panic("input: a change names the keyboard's gamepad type, which is the keyboard gamepad's alone")
	case c.Kind == ChangeGamepadConnected && c.GamepadType >= gamepadTypeCount:
		panic(fmt.Sprintf("input: a change names gamepad type %d, which is none", c.GamepadType))
	}
}
