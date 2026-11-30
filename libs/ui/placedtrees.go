package ui

import (
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// PlacedTree is a tree that was laid out, with where its screen lies in a window. W is
// what the caller names a window by.
type PlacedTree[I, W comparable, M, D, T any] struct {
	Tree *Tree[I, M, D, T]
	// Screen tells the trees seen through one camera, which are next to each other
	// among the PlacedTrees, from those seen through another: their elements are
	// drawn by layer together.
	Screen int
	// Layers are those the tree's visuals are drawn on, the lowest first, all or
	// some of what AppendVisualLayers answers. An element with a visual on another
	// is to the pointer as it is to the eye: not there.
	Layers []int32
	// Window is the one the screen is seen in, Area the part of it that shows the
	// screen, in the window's points, and PointsToUnits what takes such a point to
	// one of the screen.
	Window        W
	Area          m.Rect
	PointsToUnits m.Mat2x3
	// TakesPointer is whether the pointer reaches the tree, as it does not where the
	// tree is drawn into a texture or not at all.
	TakesPointer bool
}

// PlacedTrees are trees that were laid out, in the order they are drawn: of the trees of
// one screen a later one's elements lie over an earlier one's within a layer, and of two
// screens everything in the later over everything in the earlier.
type PlacedTrees[I, W comparable, M, D, T any] []PlacedTree[I, W, M, D, T]

// Target is what the pointer is over, as PlacedTrees.FindTarget answers it.
type Target[I comparable] struct {
	// ID is the target's, absent where an element takes the pointer and neither it nor
	// any around it has an ID. What follows is then zero.
	ID m.Maybe[I]
	// IsDisabled is whether the target is disabled: it takes the pointer, and nothing
	// is reported of it.
	IsDisabled bool
	// Position is where the pointer is, in the units of the target's screen, and Rect
	// the target's whole rectangle.
	Position m.Vec2
	Rect     m.Rect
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
// is left of what they were asked to scroll: each element ScrollIntoView named is shown, the
// first in the trees, in their order, and where ScrollTo asked an area no tree has to be, is
// kept until one does.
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
		if !placed.TakesPointer || placed.Window != window || !holdsPoint(placed.Area, point) {
			continue
		}
		position := placed.PointsToUnits.TransformPoint(point)
		if topmost, target := placed.Tree.findTarget(position, placed.Layers, lowestLayer); topmost != nil {
			found = pointerHit[I, W, M, D, T]{placed: placed, topmost: topmost, target: target, position: position}
			lowestLayer = int64(topmost.layer) + 1
		}
	}
	return found
}

// findElement answers the first element with id in the trees that take window's pointer,
// and its tree, nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findElement(
	window W, id I,
) (*declaredElement[I, M, D, T], *PlacedTree[I, W, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if !placed.TakesPointer || placed.Window != window {
			continue
		}
		if found, ok := placed.Tree.elementsByID[id]; ok {
			return found, placed
		}
	}
	return nil, nil
}

// isDisabled is whether there are elements with id in the trees that take window's
// pointer, and all of them are disabled.
func (trees PlacedTrees[I, W, M, D, T]) isDisabled(window W, id I) bool {
	isFound := false
	for index := range trees {
		placed := &trees[index]
		if !placed.TakesPointer || placed.Window != window {
			continue
		}
		for found := placed.Tree.elementsByID[id]; found != nil; found = found.nextSharingID {
			if !found.isDisabled() {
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

// scrollIntoView shows the first element with id, if there is one, by the scroll areas around
// it.
func (trees PlacedTrees[I, W, M, D, T]) scrollIntoView(id I) {
	for index := range trees {
		if found := trees[index].Tree.elementsByID[id]; found != nil {
			found.scrollIntoView()
			return
		}
	}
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
