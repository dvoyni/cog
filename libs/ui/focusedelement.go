package ui

import "github.com/dvoyni/cog/libs/m"

// focusedElement is an element that has focus, as it was last laid out.
type focusedElement[I comparable] struct {
	id I
	// rect is its whole rectangle, in the units of its screen, and pointsToUnits what
	// takes its window's points to them.
	rect          m.Rect
	pointsToUnits m.Mat2x3
}

// makeFocusedElement answers declared, an element of placed with an ID, as it would be
// focused.
func makeFocusedElement[I, W comparable, M, D, T any](
	placed *PlacedTree[I, W, M, D, T], declared *declaredElement[I, M, D, T],
) focusedElement[I] {
	id, _ := declared.id.Get()
	return focusedElement[I]{
		id:            id,
		rect:          placed.Tree.scaleToUnits(declared.box()),
		pointsToUnits: placed.PointsToUnits,
	}
}

// findRectInPoints answers the rectangle in its window's points, which navigation goes by.
func (focused *focusedElement[I]) findRectInPoints() m.Rect {
	unitsToPoints, _ := focused.pointsToUnits.Inverse()
	return unitsToPoints.TransformRect(focused.rect)
}

// makeInteraction answers the interaction of kind with the element, the pointer being at
// position, in its window's points.
func (focused *focusedElement[I]) makeInteraction(kind InteractionKind, position m.Vec2) Interaction[I] {
	return Interaction[I]{
		ID:       focused.id,
		Kind:     kind,
		Button:   ButtonNone,
		Position: focused.pointsToUnits.TransformPoint(position),
		Rect:     focused.rect,
	}
}
