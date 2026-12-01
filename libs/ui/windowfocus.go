package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// windowFocus is the focus of one window.
type windowFocus[I, W comparable] struct {
	window W
	// focused is the element that has focus, absent where none does, and told the one
	// the caller was last told has it.
	focused m.Maybe[followedElement[I]]
	told    m.Maybe[followedElement[I]]
	// isLookShown is whether navigation was used in the window after the pointer was.
	isLookShown bool
	// isTakenByKeeper is whether the last layout gave focus to what a focus keeper that appeared
	// has first, which is then yet to be brought into view.
	isTakenByKeeper bool
	// isByClick is whether a click gave focus to what has it, and beforeClick what had it
	// before, absent where nothing did, which has it again once what has it, being a text
	// field, is edited no more.
	isByClick   bool
	beforeClick m.Maybe[followedElement[I]]
}

// findWindowFocus answers window's among focuses, valid as long as their places, nil where
// it is not there.
func findWindowFocus[I, W comparable](focuses []windowFocus[I, W], window W) *windowFocus[I, W] {
	index := slices.IndexFunc(focuses, func(focus windowFocus[I, W]) bool { return focus.window == window })
	if index < 0 {
		return nil
	}
	return &focuses[index]
}

// findOrAddWindowFocus answers window's among focuses, valid as long as their places, adding it
// where it is not there.
func findOrAddWindowFocus[I, W comparable](focuses *[]windowFocus[I, W], window W) *windowFocus[I, W] {
	if focus := findWindowFocus(*focuses, window); focus != nil {
		return focus
	}
	*focuses = append(*focuses, windowFocus[I, W]{window: window})
	return &(*focuses)[len(*focuses)-1]
}

// findID answers the ID that has focus, and whether there is one.
func (focus *windowFocus[I, W]) findID() (I, bool) {
	focused, ok := focus.focused.Get()
	return focused.id, ok
}

// goBackFrom has focus, where a click gave it to the element with id and that has it, be on what
// had it before, or on nothing where nothing did, unless that is no longer there.
func (focus *windowFocus[I, W]) goBackFrom[M, D, T any](trees PlacedTrees[I, W, M, D, T], id I) {
	focusedID, _ := focus.findID()
	if !focus.isByClick || focusedID != id {
		return
	}
	earlier, ok := focus.beforeClick.Get()
	if !ok {
		focus.focused = m.Maybe[followedElement[I]]{}
		return
	}
	if placed, declared := trees.findFocusable(focus.window, earlier.id); declared != nil {
		focus.focused = m.Some(makeFollowedElement(placed, declared))
	}
}

// follow brings the focus in step with trees, just laid out, keeper being the window's
// innermost focus keeper, if it has one: it stays with an element that is still there, and
// goes to the one nearest to where it was otherwise. One that keeper has is inside it, goes
// from keeper itself to the first inside, and is keeper's own where there is none.
func (focus *windowFocus[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T], keeper m.Maybe[I]) {
	earlier, ok := focus.focused.Get()
	if !ok {
		return
	}
	placed, declared := trees.findFocusable(focus.window, earlier.id)
	switch {
	case placed == nil || !declared.isInside(keeper):
		focus.focused = m.Maybe[followedElement[I]]{}
		if keeper != m.Some(earlier.id) {
			focus.focused = trees.findNearestNavigable(focus.window, earlier.findRectInPoints(), keeper)
		}
		if !focus.focused.Present() {
			focus.focused = trees.findFirstKept(focus.window, keeper)
		}
	case placed.TakesPointer:
		focus.focused = m.Some(makeFollowedElement(placed, declared))
	}
	// Where the screen shows nothing for now, as a minimized window's, the element lies
	// where it last showed.
}
