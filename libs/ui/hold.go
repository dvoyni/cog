package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// hold is a target's claim on a button pressed on it.
type hold[I, W comparable] struct {
	// followedElement is the holder.
	followedElement[I]
	// down is the press, as it was told, and window the one the button was pressed in.
	down   Interaction[I]
	window W
	// pressPoint is where the button was pressed, in the window's points, and pressTime
	// when, as the Interface counts time.
	pressPoint m.Vec2
	pressTime  time.Duration
	// clickCount is how many clicks, each soon after the one before, a click of it makes.
	clickCount int
	// isByNavigation is whether the press is NavigationPress's, of what had focus, which has
	// no pressPoint and cannot drag, and not the pointer's.
	isByNavigation bool
	// isPastThreshold is whether the pointer has been further from pressPoint than the drag
	// threshold, as an update ended or the button was released, which starts a drag and rules a
	// long press out, and isLongPress whether the hold was told to be a long press.
	isPastThreshold bool
	isLongPress     bool
	// isDraggable is whether the target was draggable as it was pressed, isDragging
	// whether the drag is on, and toldPoint where the pointer was, in the window's
	// points, as the drag's movement was last told.
	isDraggable bool
	isDragging  bool
	toldPoint   m.Vec2
	// thumbGrab is how far into the thumb of the scrollbar whose part is the target the pointer
	// is, and thumbPointer where along the bar it was last, both in the units of the screen.
	thumbGrab    float32
	thumbPointer float32
	// cursor is the pointer's shape over the target as it was last laid out.
	cursor m.Maybe[CursorShape]
}

// movesThumb is whether the pointer moves a thumb by it, as the left button does held on a part of
// a scrollbar.
func (held *hold[I, W]) movesThumb() bool {
	return held.part != PartNone && held.down.Button == ButtonLeft
}

// isOfButton is whether it is the pointer's hold of button.
func (held *hold[I, W]) isOfButton(button PointerButton) bool {
	return held.down.Button == button && !held.isByNavigation
}

// follow takes what trees, just laid out, make of the target, which stays as it was where
// they have none.
func (held *hold[I, W]) follow[M, D, T any](trees PlacedTrees[I, W, M, D, T]) {
	if found := held.followedElement.follow(trees, held.window); found != nil {
		held.cursor = found.findCursorShape()
	}
}

// makeInteraction answers the interaction of kind, the pointer at point of the window.
func (held *hold[I, W]) makeInteraction(kind InteractionKind, point m.Vec2) Interaction[I] {
	return held.followedElement.makeInteraction(kind, held.down.Button, point)
}

// pressLong appends the interaction of a long press, the pointer at point of the window, now,
// as the Interface counts time, once the button has been held for longPressTime and the pointer
// has not been past the drag threshold. It tells none where longPressTime is zero, the hold is
// navigation's or it has told one already.
func (held *hold[I, W]) pressLong(
	point m.Vec2, now, longPressTime time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	if longPressTime == 0 || held.isByNavigation || held.isLongPress || held.isPastThreshold ||
		now-held.pressTime < longPressTime {
		return interactions
	}
	held.isLongPress = true
	return append(interactions, held.makeInteraction(InteractionLongPress, point))
}

// startDrag begins the drag of a draggable target, the pointer at point of the window, once
// it has been past the drag threshold, and appends the interaction. dropTarget is the ID under
// the pointer.
func (held *hold[I, W]) startDrag(point m.Vec2, dropTarget m.Maybe[I], interactions []Interaction[I]) []Interaction[I] {
	if !held.isDraggable || held.isDragging || !held.isPastThreshold {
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
