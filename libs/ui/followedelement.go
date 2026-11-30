package ui

import "github.com/dvoyni/cog/libs/m"

// followedElement is an element with an ID as it was last laid out, told of once the pointer
// or focus has left it or trees no longer declare it too.
type followedElement[I comparable] struct {
	id I
	// rect is its whole rectangle, in the units of its screen, and pointsToUnits what
	// takes its window's points to them.
	rect          m.Rect
	pointsToUnits m.Mat2x3
}

// makeFollowedElement answers declared, an element of placed with an ID, to be followed.
func makeFollowedElement[I, W comparable, M, D, T any](
	placed *PlacedTree[I, W, M, D, T], declared *declaredElement[I, M, D, T],
) followedElement[I] {
	id, _ := declared.id.Get()
	return followedElement[I]{
		id:            id,
		rect:          placed.Tree.scaleToUnits(declared.box()),
		pointsToUnits: placed.PointsToUnits,
	}
}

// follow takes what trees, just laid out, make of the element in window, which it answers. It
// stays as it was where they have none, and the answer is nil.
func (followed *followedElement[I]) follow[W comparable, M, D, T any](
	trees PlacedTrees[I, W, M, D, T], window W,
) *declaredElement[I, M, D, T] {
	found, placed := trees.findElement(window, followed.id)
	if found != nil {
		*followed = makeFollowedElement(placed, found)
	}
	return found
}

// findRectInPoints answers the rectangle in its window's points, which navigation goes by.
func (followed *followedElement[I]) findRectInPoints() m.Rect {
	unitsToPoints, _ := followed.pointsToUnits.Inverse()
	return unitsToPoints.TransformRect(followed.rect)
}

// makeInteraction answers the interaction of kind by button with the element, the pointer
// being at position, in its window's points.
func (followed *followedElement[I]) makeInteraction(kind InteractionKind, button PointerButton, position m.Vec2) Interaction[I] {
	return Interaction[I]{
		ID:       followed.id,
		Kind:     kind,
		Button:   button,
		Position: followed.pointsToUnits.TransformPoint(position),
		Rect:     followed.rect,
	}
}
