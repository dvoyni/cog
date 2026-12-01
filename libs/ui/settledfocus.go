package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// SettledFocus is where focus is once trees are laid out, which Interface.SettleFocus finds
// and Interface.TakeFocus takes. The zero SettledFocus is ready, and one used again keeps
// its capacity.
type SettledFocus[I, W comparable] struct {
	windows []windowFocus[I, W]
	keepers []focusKeeper[I, W]
}

// settleKeepers brings the focus keepers in step with those of trees, just laid out: focus
// goes back to where it was before one that went, and to one that appeared, inside which it
// is then to go. Of several that appeared the later is the innermost, but for one around a
// keeper that is there already, which comes outside that.
func (settled *SettledFocus[I, W]) settleKeepers[M, D, T any](trees PlacedTrees[I, W, M, D, T]) {
	for index := 0; index < len(settled.keepers); {
		keeper := settled.keepers[index]
		if _, declared := trees.findKeeper(keeper.window, keeper.id); declared != nil {
			index++
			continue
		}
		settled.keepers = slices.Delete(settled.keepers, index, index+1)
		outside, _ := settled.findFocusOutside(keeper.window, index)
		*outside = keeper.earlier
	}
	for treeIndex := range trees {
		placed := &trees[treeIndex]
		for _, declared := range placed.Tree.focusKeepers {
			id, _ := declared.id.Get()
			isNew := placed.keepsFocus(declared) && !slices.ContainsFunc(settled.keepers, func(keeper focusKeeper[I, W]) bool {
				return keeper.window == placed.Window && keeper.id == id
			})
			if !isNew {
				continue
			}
			index := slices.IndexFunc(settled.keepers, func(keeper focusKeeper[I, W]) bool {
				_, inner := trees.findKeeper(keeper.window, keeper.id)
				return declared.holds(inner)
			})
			if index < 0 {
				index = len(settled.keepers)
			}
			outside, focus := settled.findFocusOutside(placed.Window, index)
			keeper := focusKeeper[I, W]{window: placed.Window, id: id, earlier: *outside}
			*outside = m.Some(makeFollowedElement(placed, declared))
			if focus != nil {
				focus.isTakenByKeeper = true
			}
			settled.keepers = slices.Insert(settled.keepers, index, keeper)
		}
	}
}

// meet has focus be where request asks or, where that is outside a focus keeper, be there
// once the keeper goes.
func (settled *SettledFocus[I, W]) meet[M, D, T any](trees PlacedTrees[I, W, M, D, T], request FocusRequest[I, W]) {
	id, ok := request.ID.Get()
	if !ok {
		if findWindowFocus(settled.windows, request.Window) != nil {
			outside, _ := settled.findFocusOutside(request.Window, 0)
			*outside = m.Maybe[followedElement[I]]{}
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
	keeperCount := len(settled.keepers)
	for ; keeperCount > 0; keeperCount-- {
		keeper := settled.keepers[keeperCount-1]
		if keeper.window == found.Window && declared.isKeptBy(keeper.id) {
			break
		}
	}
	outside, focus := settled.findFocusOutside(found.Window, keeperCount)
	*outside = m.Some(makeFollowedElement(found, declared))
	if focus != nil {
		focus.isTakenByKeeper = false
	}
}

// findFocusOutside answers what has window's focus outside the keepers from index on: what
// the window's first of them gives it back to or, where there is none, what has it, whose
// focus it answers too. Both are valid until a keeper or a window is added or removed.
func (settled *SettledFocus[I, W]) findFocusOutside(window W, index int) (*m.Maybe[followedElement[I]], *windowFocus[I, W]) {
	for ; index < len(settled.keepers); index++ {
		if keeper := &settled.keepers[index]; keeper.window == window {
			return &keeper.earlier, nil
		}
	}
	focus := findOrAddWindowFocus(&settled.windows, window)
	return &focus.focused, focus
}

// FocusRequest is one thing the caller asks of focus, for Interface.SettleFocus.
type FocusRequest[I, W comparable] struct {
	// ID is that of the element focus goes to, absent where Window's focus is cleared. While
	// an element keeps focus inside it, a request for one outside, or for none, says what has
	// focus once that element goes.
	ID m.Maybe[I]
	// Window is the one asked in: of elements with ID in several windows, the one in it
	// takes focus there.
	Window W
}
