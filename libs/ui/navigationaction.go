package ui

import "github.com/dvoyni/cog/libs/m"

// NavigationAction is what a player asks of focus with keys and gamepad buttons.
type NavigationAction uint8

const (
	// NavigationUp, and the three after it, move focus that way, or adjust or scroll what has
	// it.
	NavigationUp NavigationAction = iota + 1
	NavigationDown
	NavigationLeft
	NavigationRight
	// NavigationNext moves focus to what comes after it in the tree, and after the last
	// to the first, and NavigationPrevious the other way.
	NavigationNext
	NavigationPrevious
	// NavigationPress presses the element that has focus, as the left button does, until it
	// is released.
	NavigationPress
	// NavigationDismiss asks for what keeps focus inside it to be closed or left.
	NavigationDismiss
	// NavigationPageUp scrolls what is around focus back by as much of it as shows, and
	// NavigationPageDown on by that.
	NavigationPageUp
	NavigationPageDown
)

// focusNeighbors are the IDs of the elements an author named for focus to move to, indexed
// by the direction.
type focusNeighbors[I comparable] [NavigationRight + 1]m.Maybe[I]

// ActsWhileTyping is whether a key of the keyboard presses the action while a text field is edited:
// NavigationNext, NavigationPrevious and NavigationDismiss alone, which end its editing.
func (action NavigationAction) ActsWhileTyping() bool {
	return action == NavigationNext || action == NavigationPrevious || action == NavigationDismiss
}

// isDirection is whether the action is a direction.
func (action NavigationAction) isDirection() bool {
	return action >= NavigationUp && action <= NavigationRight
}

// isPage is whether the action scrolls by a page.
func (action NavigationAction) isPage() bool {
	return action == NavigationPageUp || action == NavigationPageDown
}

// axis answers the axis a direction is along, and whether it is towards its start.
func (action NavigationAction) axis() (axis axis, isBackwards bool) {
	switch action {
	case NavigationUp:
		return axisY, true
	case NavigationDown:
		return axisY, false
	case NavigationLeft:
		return axisX, true
	}
	return axisX, false
}
