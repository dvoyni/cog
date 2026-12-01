package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// Input is all that happened since the last update, for Interface.ApplyInput. W is
// what the caller names a window by.
type Input[W comparable] struct {
	// Events are what happened, in the order it did.
	Events []InputEvent[W]
	// LockedWindows are the windows whose pointer is locked, which give the
	// interface none: it is over nothing in them, and what was held in them is lost.
	LockedWindows []W
	// TimePassed is how long ago the last update's input was applied. All that happened
	// since counts as having happened at one time.
	TimePassed time.Duration
}

// InputEventKind is what an InputEvent says happened.
type InputEventKind uint8

const (
	// InputEventPointerEnter is the pointer coming into the window, and
	// InputEventPointerLeave its going out of it. A pointer in no window is over
	// nothing, wherever it is.
	InputEventPointerEnter InputEventKind = iota + 1
	InputEventPointerLeave
	// InputEventPointerMove is the pointer's move to Position, which may lie
	// outside the window while a button is held.
	InputEventPointerMove
	// InputEventPress is a press of Button at Position, and InputEventRelease its
	// release there.
	InputEventPress
	InputEventRelease
	// InputEventWindowClose is the window's end, with which what is held in it is lost.
	InputEventWindowClose
	// InputEventNavigationPress is a press of Action, and InputEventNavigationRelease its
	// release. A press of one held presses it anew.
	InputEventNavigationPress
	InputEventNavigationRelease
	// InputEventScroll is a wheel's or a touchpad's scroll by ScrollDelta, the pointer at
	// Position.
	InputEventScroll
	// InputEventNavigationScroll is a scroll of what is around the window's focus by
	// ScrollDelta, in the window's points, as a stick's is.
	InputEventNavigationScroll
	// InputEventKeyPress is a press of the keyboard's Key, which does EditingAction in a text
	// field, and InputEventKeyRelease its release. A press that comes again while the key is
	// held, as the system has it, IsRepeat.
	InputEventKeyPress
	InputEventKeyRelease
	// InputEventText is Character typed, by the key pressed last if any was.
	InputEventText
)

// InputEvent is one thing that happened in a window.
type InputEvent[W comparable] struct {
	Kind   InputEventKind
	Window W
	// Position is where the pointer is, in the window's points, for a move, a press,
	// a release and a scroll.
	Position m.Vec2
	// Button is the one pressed or released.
	Button PointerButton
	// IsMadeUp is whether the release, of a button or an action, is one the player did not
	// make, as where the window lost the keys: the hold it ends is lost, and clicks nothing.
	// A direction's is let go of by either.
	IsMadeUp bool
	// Key is the key pressed or released, as its caller numbers the keyboard's, zero standing
	// for none: of an action's press too, where a key of the keyboard presses it, whose own
	// press comes first. EditingAction is what it does, if anything, and Character the
	// character typed.
	Key           int32
	EditingAction EditingAction
	Character     rune
	// IsShiftHeld is whether Shift is held as a key or a button is pressed, with which a move in a
	// text field selects, and the left button extends what is selected in one.
	IsShiftHeld bool
	// PrintsOrEdits is whether the key, whatever is held with it, prints a character or edits text:
	// pressed while a text field of the window is edited, it presses no action until it is released,
	// where another key presses those that NavigationAction.ActsWhileTyping answers for.
	PrintsOrEdits bool
	// Action is the one pressed or released, and RepeatsItself whether a press of it comes
	// again by itself while it is held, as the system's do of a key of the keyboard, so
	// that the interface repeats none. IsRepeat is whether this press is one of those, which
	// presses and dismisses nothing.
	Action        NavigationAction
	RepeatsItself bool
	IsRepeat      bool
	// ScrollDelta is how far is scrolled, to the right and down where positive: in notches
	// of a wheel where InNotches, whole or not, and otherwise in the window's points.
	ScrollDelta m.Vec2
	InNotches   bool
}
