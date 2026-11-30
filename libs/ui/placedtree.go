package ui

import (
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
	// TakesFocus is whether elements of the tree can have Window's focus, as they cannot
	// where the tree is drawn into a texture. A tree whose window shows nothing for now,
	// as a minimized one, takes it and no pointer, and what has focus in it keeps it.
	TakesFocus bool
}

// findTarget answers the pointer's target at point, in the screen's units, nil where
// what takes the pointer there has none, and the layer of the element that takes it.
// It answers false where nothing on lowestLayer or above does.
func (placed *PlacedTree[I, W, M, D, T]) findTarget(
	point m.Vec2, lowestLayer int64,
) (target *declaredElement[I, M, D, T], layer int32, isTaken bool) {
	tree := placed.Tree
	pixel := point.Sub(m.Vec2{X: tree.screenOrigin[axisX], Y: tree.screenOrigin[axisY]}).MulS(tree.scale.pixelsPerUnit)
	for _, declared := range slices.Backward(tree.drawnElements) {
		if int64(declared.layer) < lowestLayer {
			break
		}
		if !declared.showsAt(pixel) || !placed.isThere(declared) {
			continue
		}
		if target, isTaken := declared.findTarget(); isTaken {
			return target, declared.layer, true
		}
	}
	return nil, 0, false
}

// takesFocusOf is whether elements of the tree can have window's focus.
func (placed *PlacedTree[I, W, M, D, T]) takesFocusOf(window W) bool {
	return placed.TakesFocus && placed.Window == window
}

// isThere is whether declared, which the tree's last LayOut reached, is there for the
// player, as one with a visual on a layer it is not drawn on is not.
func (placed *PlacedTree[I, W, M, D, T]) isThere(declared *declaredElement[I, M, D, T]) bool {
	if declared.visual == nil {
		return true
	}
	_, isSeen := slices.BinarySearch(placed.Layers, declared.layer)
	return isSeen
}

// isFocusable is whether declared, which the tree's last LayOut reached, can have focus:
// one declared focusable, with an ID, that is there.
func (placed *PlacedTree[I, W, M, D, T]) isFocusable(declared *declaredElement[I, M, D, T]) bool {
	return declared.isFocusable && declared.id.Present() && placed.isThere(declared)
}

// isNavigable is whether navigation can move focus onto declared: one that can have it, is
// not disabled, and shows somewhere, whether or not scrolled out of sight.
func (placed *PlacedTree[I, W, M, D, T]) isNavigable(declared *declaredElement[I, M, D, T]) bool {
	return placed.TakesPointer && placed.isFocusable(declared) && !declared.isDisabled()
}

// findFocusable answers the first element with id that can have focus, nil where there is
// none.
func (placed *PlacedTree[I, W, M, D, T]) findFocusable(id I) *declaredElement[I, M, D, T] {
	var first *declaredElement[I, M, D, T]
	for found := placed.Tree.elementsByID[id]; found != nil; found = found.nextSharingID {
		if placed.isFocusable(found) && (first == nil || found.orderInTree < first.orderInTree) {
			first = found
		}
	}
	return first
}
