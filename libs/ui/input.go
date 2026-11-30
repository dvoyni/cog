package ui

import "github.com/dvoyni/cog/libs/m"

// Input is all that happened since the last update, for Interface.ApplyInput. W is
// what the caller names a window by.
type Input[W comparable] struct {
	// Events are what happened, in the order it did.
	Events []InputEvent[W]
	// LockedWindows are the windows whose pointer is locked, which give the
	// interface none: it is over nothing in them.
	LockedWindows []W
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
	// InputEventWindowClose is the window's end.
	InputEventWindowClose
)

// InputEvent is one thing that happened in a window.
type InputEvent[W comparable] struct {
	Kind   InputEventKind
	Window W
	// Position is where the pointer is, in the window's points, for a move, a press
	// and a release.
	Position m.Vec2
	// Button is the one pressed or released.
	Button PointerButton
}
