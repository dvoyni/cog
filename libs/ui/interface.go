package ui

import (
	"cmp"
	"fmt"
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// defaultDragThreshold and defaultDoubleClickTime are what an Interface goes by unless
// told otherwise.
const (
	defaultDragThreshold   float32 = 4
	defaultDoubleClickTime         = 500 * time.Millisecond
)

// Interface is what of an interface lasts from one update to the next, whatever is
// declared: where each window's pointer is, and which elements hold its buttons. An
// update calls ApplyInput with the trees the last one laid out and, once its own are
// laid out, SettleVisualStates and FindCursorShape with those.
//
// I is the game's ID type, W what the caller names a window by, and the rest are its
// trees'. The zero Interface is ready. Only ApplyInput, KeepScrollPositions and the setters
// change it, so the rest may be called beside each other.
type Interface[I, W comparable, M, D, T any] struct {
	pointers []pointer[W]
	// holds are the buttons held, each by one target, the first pressed first.
	holds []hold[I, W]
	// scrollPositions are where the scroll areas not at their start are, in the units of
	// their screens, whether declared or not.
	scrollPositions map[I]m.Vec2
	// time is the input's time passed altogether, and lastClick the hold whose release
	// was the last click, until the next press.
	time      time.Duration
	lastClick m.Maybe[hold[I, W]]
	// dragThreshold and doubleClickTime are what the setters were given, zero for the
	// defaults.
	dragThreshold   float32
	doubleClickTime time.Duration
}

// SetDragThreshold sets how far the pointer moves from where a button was pressed, in the
// window's points, before it drags, and how far apart the presses of a double click may be.
// Zero is 4. A threshold below zero, infinite or NaN panics.
func (state *Interface[I, W, M, D, T]) SetDragThreshold(points float32) {
	if points < 0 {
		panic(fmt.Sprintf("ui: a drag cannot start %v points from its press", points))
	}
	state.dragThreshold = requireFinite("SetDragThreshold", points)
}

// SetDoubleClickTime sets how long after the press of a click the press of another makes
// that one a double click. Zero is 500 ms. A time below zero panics.
func (state *Interface[I, W, M, D, T]) SetDoubleClickTime(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: a double click cannot take %v", duration))
	}
	state.doubleClickTime = duration
}

// ApplyInput applies input, all that happened since the last call, to trees, those last
// laid out, and appends what happened to their elements to interactions, in the order it
// did, and answers it.
//
// A press and a release are each tested where they happened. One whose pointer is in no
// window, or in one that locks it, is over nothing, and so is one on a target that is
// disabled, which takes the pointer from what lies beneath all the same. Movement is handled
// once, where the pointer is after it all. A hold lost without a release ends with
// InteractionCancel.
func (state *Interface[I, W, M, D, T]) ApplyInput(
	trees PlacedTrees[I, W, M, D, T], input Input[W], interactions []Interaction[I],
) []Interaction[I] {
	trees.requireInOrder()
	state.time += input.TimePassed
	for index := range state.holds {
		state.holds[index].follow(trees)
	}
	for _, window := range input.LockedWindows {
		state.findPointer(window)
	}
	for index := range state.pointers {
		pointer := &state.pointers[index]
		pointer.isLocked = slices.Contains(input.LockedWindows, pointer.window)
	}
	interactions = state.cancelHolds(func(held hold[I, W]) bool {
		return slices.Contains(input.LockedWindows, held.window) || trees.isDisabled(held.window, held.down.ID)
	}, interactions)
	for _, event := range input.Events {
		switch event.Kind {
		case InputEventWindowClose:
			interactions = state.forgetWindow(event.Window, interactions)
			continue
		case InputEventFocusLoss:
			interactions = state.cancelHolds(func(hold[I, W]) bool { return true }, interactions)
			continue
		}
		pointer := state.findPointer(event.Window)
		switch event.Kind {
		case InputEventPointerEnter:
			pointer.isInside = true
		case InputEventPointerLeave:
			pointer.isInside = false
		case InputEventPointerMove:
			pointer.position = event.Position
		case InputEventPress:
			pointer.position = event.Position
			interactions = state.press(event, pointer.findHit(trees), interactions)
		case InputEventRelease:
			pointer.position = event.Position
			interactions = state.release(event, pointer.findHit(trees), interactions)
		}
	}
	for index := range state.pointers {
		pointer := &state.pointers[index]
		hit := pointer.findHit(trees)
		pointer.isOverElement = hit.placed != nil
		interactions = state.dragHolds(pointer.window, pointer.position, hit.describeTarget().ID, interactions)
	}
	return interactions
}

// SettleVisualStates puts the elements of trees, just laid out, in the visual states
// their input gives them: pressed, for what holds a button, with what is inside it.
func (state *Interface[I, W, M, D, T]) SettleVisualStates(trees PlacedTrees[I, W, M, D, T]) {
	for index := range state.holds {
		for _, placed := range trees {
			placed.Tree.addInteractionStates(state.holds[index].down.ID, VisualStateFlagPressed)
		}
	}
}

// IsPointerTaken answers whether the interface has window's pointer as the last ApplyInput
// left it: over an element, or holding a button for one.
func (state *Interface[I, W, M, D, T]) IsPointerTaken(window W) bool {
	return slices.ContainsFunc(state.pointers, func(pointer pointer[W]) bool {
		return pointer.window == window && pointer.isOverElement
	}) || slices.ContainsFunc(state.holds, func(hold hold[I, W]) bool { return hold.window == window })
}

// ReadScrollPositions has positions be where the scroll areas are, for the trees declared next
// to be laid out by. It changes nothing of the Interface, as laying out by them does not.
func (state *Interface[I, W, M, D, T]) ReadScrollPositions(positions *ScrollPositions[I]) {
	positions.readFrom(state.scrollPositions)
}

// KeepScrollPositions keeps what a layout by positions, which ReadScrollPositions filled,
// changed of where the scroll areas are.
func (state *Interface[I, W, M, D, T]) KeepScrollPositions(positions *ScrollPositions[I]) {
	for id, position := range positions.changed {
		if position == (m.Vec2{}) {
			delete(state.scrollPositions, id)
			continue
		}
		if state.scrollPositions == nil {
			state.scrollPositions = make(map[I]m.Vec2)
		}
		state.scrollPositions[id] = position
	}
}

// FindCursorShape answers the shape Element.Cursor gives window's pointer over trees, just
// laid out, and whether any does. While an element holds a button in the window it is the
// shape over that one, the first pressed of several, wherever the pointer is, and the last
// it had where trees no longer declare it. Otherwise it is the shape over the topmost
// element under the pointer.
func (state *Interface[I, W, M, D, T]) FindCursorShape(trees PlacedTrees[I, W, M, D, T], window W) (CursorShape, bool) {
	for index := range state.holds {
		if held := &state.holds[index]; held.window == window {
			if found, _ := trees.findElement(window, held.down.ID); found != nil {
				return found.findCursorShape().Get()
			}
			return held.cursor.Get()
		}
	}
	// Most screens have none, and are not searched for one.
	if !slices.ContainsFunc(trees, func(placed PlacedTree[I, W, M, D, T]) bool { return placed.Tree.hasCursors }) {
		return CursorShapeDefault, false
	}
	for index := range state.pointers {
		if pointer := &state.pointers[index]; pointer.window == window {
			return pointer.findHit(trees).topmost.findCursorShape().Get()
		}
	}
	return CursorShapeDefault, false
}

// press has the target of hit hold the button event presses, unless there is none or it is
// disabled, and appends the interaction.
func (state *Interface[I, W, M, D, T]) press(
	event InputEvent[W], hit pointerHit[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	// A button pressed again was released unseen.
	interactions = state.cancelHolds(func(held hold[I, W]) bool { return held.down.Button == event.Button }, interactions)
	earlier, isLater := state.lastClick.Get()
	state.lastClick = m.Maybe[hold[I, W]]{}
	target := hit.describeTarget()
	id, ok := target.ID.Get()
	if !ok || target.IsDisabled {
		return interactions
	}
	down := Interaction[I]{
		ID: id, Kind: InteractionDown, Button: event.Button, Position: target.Position, Rect: target.Rect,
	}
	held := hold[I, W]{
		down:          down,
		window:        event.Window,
		pointsToUnits: hit.placed.PointsToUnits,
		pressPoint:    event.Position,
		pressTime:     state.time,
		clickCount:    1,
		isDraggable:   hit.target.isDraggable,
		cursor:        hit.target.findCursorShape(),
	}
	if isLater && earlier.down.ID == id && earlier.down.Button == event.Button && earlier.window == event.Window &&
		state.time-earlier.pressTime <= cmp.Or(state.doubleClickTime, defaultDoubleClickTime) &&
		event.Position.Distance(earlier.pressPoint) <= state.findDragThreshold() {
		held.clickCount = earlier.clickCount + 1
	}
	state.holds = append(state.holds, held)
	return append(interactions, down)
}

// release ends the hold of the button event releases, if there is one, and appends the
// interactions: the end of its drag, or a click, where the target of hit is what holds it,
// and the second of two is a double one.
func (state *Interface[I, W, M, D, T]) release(
	event InputEvent[W], hit pointerHit[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	index := slices.IndexFunc(state.holds, func(hold hold[I, W]) bool { return hold.down.Button == event.Button })
	if index < 0 {
		return interactions
	}
	held := state.holds[index]
	state.holds = slices.Delete(state.holds, index, index+1)
	target := hit.describeTarget()
	// A release a system makes up names whichever window it does.
	point := state.findPointer(held.window).position
	interactions = held.startDrag(point, state.findDragThreshold(), target.ID, interactions)
	interactions = held.tellDrag(InteractionDragEnd, point, target.ID, interactions)
	interaction := held.makeInteraction(InteractionUp, point)
	id, ok := target.ID.Get()
	isClick := !held.isDragging && ok && id == held.down.ID && !target.IsDisabled
	if !isClick {
		return append(interactions, interaction)
	}
	interaction.Position = target.Position
	interaction.Rect = target.Rect
	interactions = append(interactions, interaction)
	interaction.Kind = InteractionClick
	interactions = append(interactions, interaction)
	state.lastClick = m.Some(held)
	if held.clickCount%2 == 0 {
		interaction.Kind = InteractionDoubleClick
		interactions = append(interactions, interaction)
	}
	return interactions
}

// dragHolds drags what is held in window, whose pointer is at point, over dropTarget, as
// the update ends, and appends the interactions.
func (state *Interface[I, W, M, D, T]) dragHolds(
	window W, point m.Vec2, dropTarget m.Maybe[I], interactions []Interaction[I],
) []Interaction[I] {
	for index := range state.holds {
		held := &state.holds[index]
		if held.window != window {
			continue
		}
		interactions = held.startDrag(point, state.findDragThreshold(), dropTarget, interactions)
		interactions = held.tellDrag(InteractionDrag, point, dropTarget, interactions)
	}
	return interactions
}

// cancelHolds ends the holds isLost answers true of, whose buttons were not released, and
// appends the interactions.
func (state *Interface[I, W, M, D, T]) cancelHolds(
	isLost func(held hold[I, W]) bool, interactions []Interaction[I],
) []Interaction[I] {
	state.holds = slices.DeleteFunc(state.holds, func(held hold[I, W]) bool {
		if !isLost(held) {
			return false
		}
		interactions = append(interactions, held.makeInteraction(InteractionCancel, state.findPointer(held.window).position))
		return true
	})
	return interactions
}

// findDragThreshold answers the drag threshold in force.
func (state *Interface[I, W, M, D, T]) findDragThreshold() float32 {
	return cmp.Or(state.dragThreshold, defaultDragThreshold)
}

// findPointer answers window's pointer, which is valid until the next call, adding it
// where there is none yet.
func (state *Interface[I, W, M, D, T]) findPointer(window W) *pointer[W] {
	index := slices.IndexFunc(state.pointers, func(pointer pointer[W]) bool { return pointer.window == window })
	if index < 0 {
		index = len(state.pointers)
		state.pointers = append(state.pointers, pointer[W]{window: window})
	}
	return &state.pointers[index]
}

// forgetWindow lets go of window's pointer, and of what is held in it, and appends the
// interactions.
func (state *Interface[I, W, M, D, T]) forgetWindow(window W, interactions []Interaction[I]) []Interaction[I] {
	interactions = state.cancelHolds(func(held hold[I, W]) bool { return held.window == window }, interactions)
	state.pointers = slices.DeleteFunc(state.pointers, func(pointer pointer[W]) bool { return pointer.window == window })
	return interactions
}

// pointer is the pointer of one window.
type pointer[W comparable] struct {
	window W
	// position is where it last was, in the window's points.
	position m.Vec2
	// isInside is whether it is in the window, isLocked whether the window locks it,
	// and isOverElement whether it was over an element as the last ApplyInput ended.
	isInside      bool
	isLocked      bool
	isOverElement bool
}

// findHit answers what the pointer is over in trees: nothing outside its window, or in one
// that locks it.
func (pointer *pointer[W]) findHit[I comparable, M, D, T any](trees PlacedTrees[I, W, M, D, T]) pointerHit[I, W, M, D, T] {
	if !pointer.isInside || pointer.isLocked {
		return pointerHit[I, W, M, D, T]{}
	}
	return trees.findHit(pointer.window, pointer.position)
}
