package input

import "github.com/dvoyni/cog/plugins/platform"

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
	// ChangeScroll reports a scroll over the window under the pointer:
	// ScrollDelta and ScrollLines.
	ChangeScroll
	// ChangePointerEnter reports the pointer come over a window, at Position.
	ChangePointerEnter
	// ChangePointerLeave reports the pointer gone from a window.
	ChangePointerLeave
	// ChangeLayout reports that the keyboard layout changed. It names no
	// Window: the keyboard is global. input asks the KeyboardMouseSocket for
	// the new labels as it folds it.
	ChangeLayout
)

// Change is one raw change a socket reports, which ProcessInput folds into
// the State and publishes as an event. It is pointer-free. Every change but
// ChangeLayout names a Window. One naming a window platform's window state
// does not know is dropped, since the window may have closed meanwhile,
// except that a loss of the focus still releases the keys held. A key change
// names one of the Keys; any other panics.
type Change struct {
	Kind   ChangeKind
	Window platform.Window
	// Key, Pressed, Modifiers and Position are a ChangeKey's, as KeyEvent
	// carries them. Position is also a ChangePointerMove's and a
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
	// repeat and label are a ChangeKey's, which input takes from the State's
	// held keys and labels as it folds it.
	repeat bool
	label  rune
	// Char is a ChangeText's character.
	Char rune
	// Focused is a ChangeFocus's: false when the focus is lost.
	Focused bool
}
