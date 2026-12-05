package ui

import (
	"cmp"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// PlacedTrees are trees that were laid out, in the order they are drawn: of the trees of
// one screen a later one's elements lie over an earlier one's within a layer, and of two
// screens everything in the later over everything in the earlier.
type PlacedTrees[I, W comparable, M, D, T any] []PlacedTree[I, W, M, D, T]

// Target is what the pointer is over, as PlacedTrees.FindTarget answers it.
type Target[I comparable] struct {
	// ID is the target's, absent where an element takes the pointer and neither it nor
	// any around it has an ID. What follows is then zero.
	ID m.Maybe[I]
	// Part is the part of that element the target is.
	Part Part
	// IsDisabled is whether the target is disabled: it takes the pointer, and nothing
	// is reported of it.
	IsDisabled bool
	// Position is where the pointer is, in the units of the target's screen, and Rect
	// the target's whole rectangle.
	Position m.Vec2
	Rect     m.Rect
}

// findEnabledID answers the target's ID, and whether there is one that is not disabled.
func (target Target[I]) findEnabledID() (I, bool) {
	id, hasID := target.ID.Get()
	return id, hasID && !target.IsDisabled
}

// FindTarget answers what the pointer is over at point, in window's points, and whether
// any element takes it there. It goes to the topmost element that shows at the point,
// drawn or not, and its target is that element if it has an ID, or else the nearest
// around it that does. One that ignores hit tests, reached on the way to the target,
// lets the pointer through to what lies beneath.
func (trees PlacedTrees[I, W, M, D, T]) FindTarget(window W, point m.Vec2) (Target[I], bool) {
	trees.requireInOrder()
	hit := trees.findHit(window, point)
	return hit.describeTarget(), hit.placed != nil
}

// SettleScrollPositions settles in positions, which the trees, just laid out, were given, what
// is left of what they were asked to scroll: the areas around each element ScrollIntoView named
// glide to show it, the first in the trees, in their order, and where ScrollTo asked an area no
// tree has to be, is kept until one does.
func (trees PlacedTrees[I, W, M, D, T]) SettleScrollPositions(positions *ScrollPositions[I]) {
	for id, position := range positions.requested {
		if !trees.haveScrollArea(id) {
			positions.keepPosition(id, position)
		}
	}
	clear(positions.requested)
	for index := range trees {
		for _, id := range trees[index].Tree.idsToShow {
			trees.scrollIntoView(id)
		}
	}
}

// findHit answers what a pointer at point of window is over, as FindTarget does.
func (trees PlacedTrees[I, W, M, D, T]) findHit(window W, point m.Vec2) pointerHit[I, W, M, D, T] {
	var found pointerHit[I, W, M, D, T]
	lowestLayer := int64(math.MinInt32)
	for index := range slices.Backward(trees) {
		placed := &trees[index]
		if found.placed != nil && placed.Screen != found.placed.Screen {
			break
		}
		if !placed.takesPointerOf(window) || !holdsPoint(placed.Area, point) {
			continue
		}
		position := placed.PointsToUnits.TransformPoint(point)
		if topmost, target := placed.findTarget(position, lowestLayer); topmost != nil {
			found = pointerHit[I, W, M, D, T]{placed: placed, topmost: topmost, target: target, position: position}
			lowestLayer = int64(topmost.layer) + 1
		}
	}
	return found
}

// findElement answers part of the first element with id in the trees that take window's pointer,
// and its tree, nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findElement(
	window W, id I, part Part,
) (*declaredElement[I, M, D, T], *PlacedTree[I, W, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if !placed.takesPointerOf(window) {
			continue
		}
		if found := placed.Tree.findElement(id, part); found != nil {
			return found, placed
		}
	}
	return nil, nil
}

// addInteractionStates puts part of every element with id, unless it is disabled, in states, beside
// those it is in, and settles anew what is inside it.
func (trees PlacedTrees[I, W, M, D, T]) addInteractionStates(id I, part Part, states VisualStateFlags) {
	for index := range trees {
		trees[index].Tree.addInteractionStates(id, part, states)
	}
}

// addFocusStates puts every element with id in the trees that take window's focus in states,
// as addInteractionStates does.
func (trees PlacedTrees[I, W, M, D, T]) addFocusStates(window W, id I, states VisualStateFlags) {
	for index := range trees {
		if placed := &trees[index]; placed.takesFocusOf(window) {
			placed.Tree.addInteractionStates(id, PartNone, states)
		}
	}
}

// isDisabled is whether there are elements with id that have part in the trees that take window's
// pointer, and that of all of them is disabled.
func (trees PlacedTrees[I, W, M, D, T]) isDisabled(window W, id I, part Part) bool {
	isFound := false
	for index := range trees {
		placed := &trees[index]
		if !placed.takesPointerOf(window) {
			continue
		}
		for found := placed.Tree.elementsByID[id]; found != nil; found = found.nextSharingID {
			target := found.findPart(part)
			if target == nil {
				continue
			}
			if !target.isDisabled() {
				return false
			}
			isFound = true
		}
	}
	return isFound
}

// haveScrollArea is whether any of the trees has a scroll area with id.
func (trees PlacedTrees[I, W, M, D, T]) haveScrollArea(id I) bool {
	for index := range trees {
		if trees[index].Tree.findScrollArea(id) != nil {
			return true
		}
	}
	return false
}

// findScrollArea answers the first scroll area with id in the trees that take window's pointer,
// after the tree it is in, both nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findScrollArea(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if !placed.takesPointerOf(window) {
			continue
		}
		if found := placed.Tree.findScrollArea(id); found != nil {
			return placed, found
		}
	}
	return nil, nil
}

// isScrollAreaDisabled is whether the trees have scroll areas with id, and all of them are
// disabled.
func (trees PlacedTrees[I, W, M, D, T]) isScrollAreaDisabled(id I) bool {
	isFound := false
	for index := range trees {
		for found := trees[index].Tree.elementsByID[id]; found != nil; found = found.nextSharingID {
			if !found.isScrollArea() {
				continue
			}
			if !found.isDisabled() {
				return false
			}
			isFound = true
		}
	}
	return isFound
}

// scrollIntoView shows the first element with id, if there is one, by the scroll areas around
// it.
func (trees PlacedTrees[I, W, M, D, T]) scrollIntoView(id I) {
	for index := range trees {
		if found := trees[index].Tree.elementsByID[id]; found != nil {
			// No edge lies below the whole screen.
			found.scrollIntoView(float32(math.Inf(1)))
			return
		}
	}
}

// findFocusable answers the first element with id that can have window's focus, disabled or
// not, after the tree it is in, both nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findFocusable(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if !placed.takesFocusOf(window) {
			continue
		}
		if declared := placed.findFocusable(id); declared != nil {
			return placed, declared
		}
	}
	return nil, nil
}

// findTextField answers the element findFocusable does, where it is a text field, after the tree
// it is in, both nil where it is none.
func (trees PlacedTrees[I, W, M, D, T]) findTextField(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	if placed, declared := trees.findFocusable(window, id); declared != nil && declared.textField != nil {
		return placed, declared
	}
	return nil, nil
}

// findTextFieldFrom answers the text field findTextField does in window or else, where it has none,
// in the first of the trees' windows that has one.
func (trees PlacedTrees[I, W, M, D, T]) findTextFieldFrom(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	if placed, declared := trees.findTextField(window, id); declared != nil {
		return placed, declared
	}
	for index := range trees {
		if placed, declared := trees.findTextField(trees[index].Window, id); declared != nil {
			return placed, declared
		}
	}
	return nil, nil
}

// findRequestedSelection answers what the trees were asked last to have selected in the text field
// with id in window, absent where they were not.
func (trees PlacedTrees[I, W, M, D, T]) findRequestedSelection(window W, id I) m.Maybe[textSelection] {
	var requested m.Maybe[textSelection]
	for index := range trees {
		for _, request := range trees[index].Tree.textFieldRequests {
			if request.kind != textFieldRequestSetSelection || request.id != id {
				continue
			}
			if placed, _ := trees.findTextFieldFrom(trees[index].Window, id); placed != nil && placed.Window == window {
				requested = m.Some(request.selection)
			}
		}
	}
	return requested
}

// findEnabledTextField answers the text field findTextField does, unless it is disabled.
func (trees PlacedTrees[I, W, M, D, T]) findEnabledTextField(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	if placed, declared := trees.findTextField(window, id); declared != nil && !declared.isDisabled() {
		return placed, declared
	}
	return nil, nil
}

// findKeeper answers the first element with id that keeps window's focus inside it, after
// the tree it is in, both nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findKeeper(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if placed.Window != window {
			continue
		}
		for _, declared := range placed.Tree.focusKeepers {
			if declared.id == m.Some(id) && placed.keepsFocus(declared) {
				return placed, declared
			}
		}
	}
	return nil, nil
}

// findFocused answers the element that has window's focus where one with id does, after the
// tree it is in: the first that can have it, or else the focus keeper that has it for want
// of one. Both are nil where there is neither.
func (trees PlacedTrees[I, W, M, D, T]) findFocused(window W, id I) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	if placed, declared := trees.findFocusable(window, id); declared != nil {
		return placed, declared
	}
	return trees.findKeeper(window, id)
}

// findShownFocus answers what has the window's focus of focus, after the tree it is in, both nil
// where there is none or its screen shows nothing for now, as a minimized window's.
func (trees PlacedTrees[I, W, M, D, T]) findShownFocus(
	focus *windowFocus[I, W],
) (*PlacedTree[I, W, M, D, T], *declaredElement[I, M, D, T]) {
	id, ok := focus.findID()
	if !ok {
		return nil, nil
	}
	placed, declared := trees.findFocused(focus.window, id)
	if declared == nil || !placed.TakesPointer {
		return nil, nil
	}
	return placed, declared
}

// findFirstKept answers what inside window's focus keeper, whose ID keeper is, has focus
// first, or the keeper itself where nothing inside can. It is absent where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findFirstKept(window W, keeper m.Maybe[I]) m.Maybe[followedElement[I]] {
	id, ok := keeper.Get()
	if !ok {
		return m.Maybe[followedElement[I]]{}
	}
	placed, declared := trees.findKeeper(window, id)
	if first := placed.findFirstInside(declared, nil); first != nil {
		declared = first
	}
	return m.Some(makeFollowedElement(placed, declared))
}

// findNavigated answers the element action moves window's focus onto from focused, inside
// keeper where there is one, absent where it moves it nowhere.
func (trees PlacedTrees[I, W, M, D, T]) findNavigated(
	window W, focused followedElement[I], action NavigationAction, keeper m.Maybe[I],
) m.Maybe[followedElement[I]] {
	focusedTree, declared := trees.findFocusable(window, focused.id)
	if declared == nil {
		return m.Maybe[followedElement[I]]{}
	}
	if !action.isDirection() {
		return trees.findFollowing(focusedTree, declared, action == NavigationPrevious, keeper)
	}
	if declared.focusNeighbors != nil {
		if id, ok := declared.focusNeighbors[action].Get(); ok {
			placed, neighbor := trees.findFocusable(window, id)
			if neighbor != nil && placed.isNavigable(neighbor, keeper) {
				return m.Some(makeFollowedElement(placed, neighbor))
			}
		}
	}
	from := focused.findRectInPoints()
	return trees.findNearest(window, keeper, func(id m.Maybe[I], to m.Rect) (directedDistance, bool) {
		distance, isThatWay := measureDirectedDistance(from, to, action)
		return distance, isThatWay && id != declared.id
	})
}

// findNearestNavigable answers the element nearest to rectInPoints that navigation could
// move window's focus onto, inside keeper where there is one, absent where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findNearestNavigable(
	window W, rectInPoints m.Rect, keeper m.Maybe[I],
) m.Maybe[followedElement[I]] {
	return trees.findNearest(window, keeper, func(_ m.Maybe[I], to m.Rect) (directedDistance, bool) {
		return measureStraightDistance(rectInPoints, to), true
	})
}

// findNearest answers the element navigation can move window's focus onto, inside keeper
// where there is one, that measure answers the least distance of, the first drawn of those
// as near, absent where it answers false of all. measure is called with an element's ID and
// its rectangle in window's points.
func (trees PlacedTrees[I, W, M, D, T]) findNearest(
	window W, keeper m.Maybe[I], measure func(id m.Maybe[I], rectInPoints m.Rect) (directedDistance, bool),
) m.Maybe[followedElement[I]] {
	var nearest *declaredElement[I, M, D, T]
	var nearestTree *PlacedTree[I, W, M, D, T]
	var least directedDistance
	for index := range trees {
		placed := &trees[index]
		if !placed.takesFocusOf(window) {
			continue
		}
		unitsToPoints, _ := placed.PointsToUnits.Inverse()
		for _, declared := range placed.Tree.drawnElements {
			if !placed.isNavigable(declared, keeper) {
				continue
			}
			distance, ok := measure(declared.id, unitsToPoints.TransformRect(placed.Tree.scaleToUnits(declared.box())))
			if ok && (nearest == nil || distance.isNearerThan(least)) {
				nearest = declared
				nearestTree = placed
				least = distance
			}
		}
	}
	if nearest == nil {
		return m.Maybe[followedElement[I]]{}
	}
	return m.Some(makeFollowedElement(nearestTree, nearest))
}

// findFollowing answers the element navigation moves focus onto after focused, which is in
// focusedTree, or before it where isBackwards, inside keeper where there is one: in the
// order of the trees and within one in the tree's own, the first coming after the last. It
// is absent where there is no other.
func (trees PlacedTrees[I, W, M, D, T]) findFollowing(
	focusedTree *PlacedTree[I, W, M, D, T], focused *declaredElement[I, M, D, T], isBackwards bool, keeper m.Maybe[I],
) m.Maybe[followedElement[I]] {
	type place struct {
		treeIndex   int
		orderInTree int32
	}
	isBefore := func(earlier, later place) bool {
		order := cmp.Or(cmp.Compare(earlier.treeIndex, later.treeIndex), cmp.Compare(earlier.orderInTree, later.orderInTree))
		return order < 0 != isBackwards
	}
	var start place
	for index := range trees {
		if &trees[index] == focusedTree {
			start = place{index, focused.orderInTree}
		}
	}
	var following *declaredElement[I, M, D, T]
	var followingPlace place
	var isFollowingWrapped bool
	for index := range trees {
		placed := &trees[index]
		if !placed.takesFocusOf(focusedTree.Window) {
			continue
		}
		for _, declared := range placed.Tree.drawnElements {
			if !placed.isNavigable(declared, keeper) || declared.id == focused.id {
				continue
			}
			candidate := place{index, declared.orderInTree}
			isWrapped := isBefore(candidate, start)
			isSooner := isBefore(candidate, followingPlace)
			if isWrapped != isFollowingWrapped {
				isSooner = isFollowingWrapped
			}
			if following == nil || isSooner {
				following = declared
				followingPlace = candidate
				isFollowingWrapped = isWrapped
			}
		}
	}
	if following == nil {
		return m.Maybe[followedElement[I]]{}
	}
	return m.Some(makeFollowedElement(&trees[followingPlace.treeIndex], following))
}

// requireInOrder panics for trees of one screen that are not next to each other, and for
// layers that are not the lowest first.
func (trees PlacedTrees[I, W, M, D, T]) requireInOrder() {
	for index := range trees {
		if !slices.IsSorted(trees[index].Layers) {
			panic(fmt.Sprintf("ui: the layers of placed tree %d are %v, not the lowest first", index, trees[index].Layers))
		}
		if index == 0 || trees[index].Screen == trees[index-1].Screen {
			continue
		}
		for earlier := range index - 1 {
			if trees[earlier].Screen == trees[index].Screen {
				panic(fmt.Sprintf("ui: placed trees %d and %d are of one screen, and not next to each other", earlier, index))
			}
		}
	}
}
