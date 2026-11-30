package ui

import "github.com/dvoyni/cog/libs/m"

// followedTarget is a target as it was last laid out, told of after the pointer has left it
// or trees no longer declare it.
type followedTarget[I, W comparable] struct {
	id I
	// window is the one it is told of in, rect its rectangle, and pointsToUnits what takes
	// the window's points to its screen's units.
	window        W
	rect          m.Rect
	pointsToUnits m.Mat2x3
}

// follow takes what trees, just laid out, make of the target, which it answers, and which
// stays as it was where they have none.
func (followed *followedTarget[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T]) *declaredElement[I, M, D, T] {
	found, placed := trees.findElement(followed.window, followed.id)
	if found != nil {
		followed.rect = placed.Tree.scaleToUnits(found.box())
		followed.pointsToUnits = placed.PointsToUnits
	}
	return found
}

// makeInteraction answers the interaction of kind by button, the pointer at point of the
// window.
func (followed *followedTarget[I, W]) makeInteraction(kind InteractionKind, button PointerButton, point m.Vec2) Interaction[I] {
	return Interaction[I]{
		ID: followed.id, Kind: kind, Button: button,
		Position: followed.pointsToUnits.TransformPoint(point), Rect: followed.rect,
	}
}
