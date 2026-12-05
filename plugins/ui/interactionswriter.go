package ui

import "time"

// interactionsWriter is the Interactions resource's writing side, which ElevateInteractions
// answers.
type interactionsWriter[ID comparable] struct{ *interactions[ID] }

// SetDragThreshold sets how far the pointer moves from where a button was pressed before it
// drags.
func (w interactionsWriter[ID]) SetDragThreshold(points float32) {
	w.state.SetDragThreshold(points)
}

// SetLongPressTime sets how long a button is held still until it is a long press.
func (w interactionsWriter[ID]) SetLongPressTime(duration time.Duration) {
	w.state.SetLongPressTime(duration)
}
