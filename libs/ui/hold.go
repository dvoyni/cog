package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// hold is a target's claim on a button pressed on it.
type hold[I, W comparable] struct {
	// down is the press, with the target's rectangle as it was last laid out, and window
	// the one the button was pressed in.
	down   Interaction[I]
	window W
	// pointsToUnits is what takes the window's points to the target's screen's units.
	pointsToUnits m.Mat2x3
	// pressPoint is where the button was pressed, in the window's points, and pressTime
	// when, as the Interface counts time.
	pressPoint m.Vec2
	pressTime  time.Duration
	// clickCount is how many clicks, each soon after the one before, a click of it makes.
	clickCount int
	// isByNavigation is whether the press is NavigationPress's, of what had focus, which has
	// no pressPoint and cannot drag, and not the pointer's.
	isByNavigation bool
	// isDraggable is whether the target was draggable as it was pressed, isDragging
	// whether the drag is on, and toldPoint where the pointer was, in the window's
	// points, as the drag's movement was last told.
	isDraggable bool
	isDragging  bool
	toldPoint   m.Vec2
	// cursor is the pointer's shape over the target as it was last laid out.
	cursor m.Maybe[CursorShape]
}

// follow takes what trees, just laid out, make of the target, which stays as it was where
// they have none.
func (held *hold[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T]) {
	found, placed := trees.findElement(held.window, held.down.ID)
	if found == nil {
		return
	}
	held.down.Rect = placed.Tree.scaleToUnits(found.box())
	held.pointsToUnits = placed.PointsToUnits
	held.cursor = found.findCursorShape()
}

// makeInteraction answers the interaction of kind, the pointer at point of the window.
func (held *hold[I, W]) makeInteraction(kind InteractionKind, point m.Vec2) Interaction[I] {
	interaction := held.down
	interaction.Kind = kind
	interaction.Position = held.pointsToUnits.TransformPoint(point)
	return interaction
}

// startDrag begins the drag of a draggable target, the pointer at point of the window, once
// that is more than threshold points from where it was pressed, and appends the
// interaction. dropTarget is the ID under the pointer.
func (held *hold[I, W]) startDrag(
	point m.Vec2, threshold float32, dropTarget m.Maybe[I], interactions []Interaction[I],
) []Interaction[I] {
	if !held.isDraggable || held.isDragging || point.Distance(held.pressPoint) <= threshold {
		return interactions
	}
	held.isDragging = true
	held.toldPoint = held.pressPoint
	interaction := held.makeInteraction(InteractionDragStart, point)
	interaction.PressPosition = held.down.Position
	interaction.DropTarget = dropTarget
	return append(interactions, interaction)
}

// tellDrag appends the interaction of kind of a drag that is on, if it is, the pointer at
// point of the window and dropTarget the ID under it.
func (held *hold[I, W]) tellDrag(
	kind InteractionKind, point m.Vec2, dropTarget m.Maybe[I], interactions []Interaction[I],
) []Interaction[I] {
	if !held.isDragging {
		return interactions
	}
	interaction := held.makeInteraction(kind, point)
	interaction.PressPosition = held.down.Position
	interaction.Movement = interaction.Position.Sub(held.pointsToUnits.TransformPoint(held.toldPoint))
	interaction.DropTarget = dropTarget
	held.toldPoint = point
	return append(interactions, interaction)
}
