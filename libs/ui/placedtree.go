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

// findTarget answers the element that takes the pointer at point, in the screen's units,
// nil where nothing on lowestLayer or above does, and the pointer's target, nil where that
// has none.
func (placed *PlacedTree[I, W, M, D, T]) findTarget(
	point m.Vec2, lowestLayer int64,
) (topmost, target *declaredElement[I, M, D, T]) {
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
			return declared, target
		}
	}
	return nil, nil
}

// findUnitsPerPoint answers how many of the screen's units a point of the window is along an
// axis of the screen, however the screen is turned.
func (placed *PlacedTree[I, W, M, D, T]) findUnitsPerPoint(axis axis) float32 {
	unitsToPoints, _ := placed.PointsToUnits.Inverse()
	unit := [2]m.Vec2{{X: 1}, {Y: 1}}[axis]
	return 1 / unitsToPoints.TransformPoint(unit).Distance(unitsToPoints.TransformPoint(m.Vec2{}))
}

// findMovement answers how far it is between two points of the window along each axis of the
// screen, in its units.
func (placed *PlacedTree[I, W, M, D, T]) findMovement(from, to m.Vec2) [2]float32 {
	movement := placed.PointsToUnits.TransformPoint(to).Sub(placed.PointsToUnits.TransformPoint(from))
	return [2]float32{movement.X, movement.Y}
}

// takesPointerOf is whether window's pointer reaches the tree.
func (placed *PlacedTree[I, W, M, D, T]) takesPointerOf(window W) bool {
	return placed.TakesPointer && placed.Window == window
}

// takesFocusOf is whether elements of the tree can have window's focus.
func (placed *PlacedTree[I, W, M, D, T]) takesFocusOf(window W) bool {
	return placed.TakesFocus && placed.Window == window
}

// isThere is whether declared, which the tree's last LayOut reached, is there for the
// player, as one with a visual on a layer it is not drawn on is not.
func (placed *PlacedTree[I, W, M, D, T]) isThere(declared *declaredElement[I, M, D, T]) bool {
	if !declared.showsAnything() {
		return true
	}
	_, isSeen := slices.BinarySearch(placed.Layers, declared.layer)
	return isSeen
}

// isFocusable is whether declared, which the tree's last LayOut reached, can have focus:
// one declared focusable, with an ID, that is there, in a tree that takes focus.
func (placed *PlacedTree[I, W, M, D, T]) isFocusable(declared *declaredElement[I, M, D, T]) bool {
	return placed.TakesFocus && declared.isFocusable && declared.id.Present() && placed.isThere(declared)
}

// isNavigable is whether navigation can move focus onto declared, keeper being the focus
// keeper it stays inside, if there is one, which is not inside itself: an element that can
// have focus, is not disabled, and shows somewhere, whether or not scrolled out of sight.
func (placed *PlacedTree[I, W, M, D, T]) isNavigable(declared *declaredElement[I, M, D, T], keeper m.Maybe[I]) bool {
	return placed.TakesPointer && placed.isFocusable(declared) && !declared.isDisabled() && declared.isInside(keeper)
}

// keepsFocus is whether declared, one of the tree's focusKeepers, keeps its window's focus
// inside it, as it does where it is there, in a tree that takes focus.
func (placed *PlacedTree[I, W, M, D, T]) keepsFocus(declared *declaredElement[I, M, D, T]) bool {
	return placed.TakesFocus && placed.isThere(declared)
}

// findFirstInside answers what inside declared has focus first: of what navigation can move
// onto, the first in the order of the tree that is marked FocusFirst, or else the first of
// all. first is what was found before it, nil where nothing was.
func (placed *PlacedTree[I, W, M, D, T]) findFirstInside(
	declared, first *declaredElement[I, M, D, T],
) *declaredElement[I, M, D, T] {
	for child := declared.firstChild; child != nil && (first == nil || !first.isFocusedFirst); child = child.nextSibling {
		if child.hasNoCell {
			continue
		}
		if (first == nil || child.isFocusedFirst) && placed.isNavigable(child, m.Maybe[I]{}) {
			first = child
		}
		first = placed.findFirstInside(child, first)
	}
	return first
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
