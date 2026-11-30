package ui

// PointerButton is a button of the pointer, the left one where it is zero.
type PointerButton int

const (
	// ButtonNone is no button, as an interaction no button caused carries.
	ButtonNone PointerButton = iota - 1
	// ButtonLeft is the left button, and those after it the pointer's others.
	ButtonLeft
	ButtonRight
	ButtonMiddle
	Button4
	Button5
)
