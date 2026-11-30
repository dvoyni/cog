package ui

import "github.com/dvoyni/cog/libs/m"

// SettledFocus is where focus is once trees are laid out, which Interface.SettleFocus finds
// and Interface.TakeFocus takes. The zero SettledFocus is ready, and one used again keeps
// its capacity.
type SettledFocus[I, W comparable] struct {
	windows []windowFocus[I, W]
}

// meet has focus be where request asks.
func (settled *SettledFocus[I, W]) meet[M, D, T any](trees PlacedTrees[I, W, M, D, T], request FocusRequest[I, W]) {
	id, ok := request.ID.Get()
	if !ok {
		if focus := findWindowFocus(settled.windows, request.Window); focus != nil {
			focus.focused = m.Maybe[followedElement[I]]{}
		}
		return
	}
	var found *PlacedTree[I, W, M, D, T]
	var declared *declaredElement[I, M, D, T]
	for index := range trees {
		placed := &trees[index]
		if !placed.TakesFocus || found != nil && placed.Window != request.Window {
			continue
		}
		if focusable := placed.findFocusable(id); focusable != nil {
			found = placed
			declared = focusable
			if placed.Window == request.Window {
				break
			}
		}
	}
	if found == nil {
		return
	}
	focus := findWindowFocus(settled.windows, found.Window)
	if focus == nil {
		settled.windows = append(settled.windows, windowFocus[I, W]{window: found.Window})
		focus = &settled.windows[len(settled.windows)-1]
	}
	focus.focused = m.Some(makeFollowedElement(found, declared))
}

// FocusRequest is one thing the caller asks of focus, for Interface.SettleFocus.
type FocusRequest[I, W comparable] struct {
	// ID is that of the element focus goes to, absent where Window's focus is cleared.
	ID m.Maybe[I]
	// Window is the one asked in: of elements with ID in several windows, the one in it
	// takes focus there.
	Window W
}
