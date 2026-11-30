package ui

import "math/bits"

// VisualStateFlags are conditions an element is in that can change its look, never
// its size. An element is in those its parent is in, unless WithFloating hung it, as
// Element.State changes them, and its visual draws with the params
// Element.StateParams gave it for the highest of them it has any for: of two states,
// the higher is the one later here, and a game's own are above them all.
type VisualStateFlags uint32

const (
	// VisualStateFlagDisabled is the state of an element switched off.
	VisualStateFlagDisabled VisualStateFlags = 1 << iota
	// VisualStateFlagActive is the state of an element switched on or chosen, such
	// as the tab that is open.
	VisualStateFlagActive
	// VisualStateFlagFocused is the state of the element keys and gamepad buttons
	// act on.
	VisualStateFlagFocused
	// VisualStateFlagHovered is the state of an element under the pointer.
	VisualStateFlagHovered
	// VisualStateFlagPressed is the state of an element held by a press.
	VisualStateFlagPressed
	// VisualStateFlagEditing is the state of a text field being typed into.
	VisualStateFlagEditing
	// VisualStateFlagUserDefinedBase is the lowest state a game may define for
	// itself. Its others are the bits above it:
	//
	//	const (
	//		stateFlagSelected ui.VisualStateFlags = ui.VisualStateFlagUserDefinedBase << iota
	//		stateFlagPoisoned
	//	)
	VisualStateFlagUserDefinedBase
)

// findHighest answers the number of the highest state among states, counted from 1,
// and zero where there is none.
func (states VisualStateFlags) findHighest() int {
	return bits.Len32(uint32(states))
}
