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
	target, placed := trees.findTarget(window, point)
	return target, placed != nil
}

// findTarget answers the target at point, as FindTarget does, with the tree of the
// element that takes the pointer there, nil where none does.
func (trees PlacedTrees[I, W, M, D, T]) findTarget(window W, point m.Vec2) (Target[I], *PlacedTree[I, W, M, D, T]) {
	for end := len(trees); end > 0; {
		start := end - 1
		for start > 0 && trees[start-1].Screen == trees[start].Screen {
			start--
		}
		if target, placed := trees[start:end].findTargetOnScreen(window, point); placed != nil {
			return target, placed
		}
		end = start
	}
	return Target[I]{}, nil
}

// findTargetOnScreen answers what findTarget does, trees being those of one screen.
func (trees PlacedTrees[I, W, M, D, T]) findTargetOnScreen(
	window W, point m.Vec2,
) (found Target[I], foundIn *PlacedTree[I, W, M, D, T]) {
	var topmostLayer int32
	for index := range slices.Backward(trees) {
		placed := &trees[index]
		if !placed.TakesPointer || placed.Window != window || !holdsPoint(placed.Area, point) {
			continue
		}
		position := placed.PointsToUnits.TransformPoint(point)
		target, layer, isTaken := placed.Tree.findTarget(position, placed.Layers)
		if !isTaken || foundIn != nil && layer <= topmostLayer {
			continue
		}
		foundIn = placed
		topmostLayer = layer
		found = Target[I]{}
		if target != nil {
			found = Target[I]{
				ID:         target.id,
				IsDisabled: target.isDisabled(),
				Position:   position,
				Rect:       placed.Tree.scaleToUnits(target.box()),
			}
		}
	}
	return found, foundIn
}

// findElement answers the rectangle of the first element with id in the trees that take
// window's pointer, in the units of its screen, and its tree, nil where there is none.
func (trees PlacedTrees[I, W, M, D, T]) findElement(window W, id I) (m.Rect, *PlacedTree[I, W, M, D, T]) {
	for index := range trees {
		placed := &trees[index]
		if !placed.TakesPointer || placed.Window != window {
			continue
		}
		if rect, ok := placed.Tree.Rect(id); ok {
			return rect, placed
		}
	}
	return m.Rect{}, nil
}
