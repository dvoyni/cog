package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
)

// Interface is what of an interface lasts from one update to the next, whatever is
// declared: where each window's pointer is, and which elements hold its buttons. An
// update calls ApplyInput with the trees the last one laid out and, once its own are
// laid out, SettleVisualStates with those.
//
// I is the game's ID type, W what the caller names a window by, and the rest are its
// trees'. The zero Interface is ready. Only ApplyInput and KeepScrollPositions change it, so
// the rest may be called beside each other.
type Interface[I, W comparable, M, D, T any] struct {
	pointers []pointer[W]
	// holds are the buttons held, each by one target.
	holds []hold[I, W]
	// scrollPositions are where the scroll areas not at their start are, in the units of
	// their screens, whether declared or not.
	scrollPositions map[I]m.Vec2
}

// ApplyInput applies input, all that happened since the last call, to trees, those last
// laid out, and appends what happened to their elements to interactions, in the order it
// did, and answers it.
//
// A press and a release are each tested where they happened. One whose pointer is in no
// window, or in one that locks it, is over nothing, and so is one on a target that is
// disabled, which takes the pointer from what lies beneath all the same.
func (state *Interface[I, W, M, D, T]) ApplyInput(
	trees PlacedTrees[I, W, M, D, T], input Input[W], interactions []Interaction[I],
) []Interaction[I] {
	trees.requireInOrder()
	for index := range state.holds {
		held := &state.holds[index]
		if rect, placed := trees.findElement(held.window, held.down.ID); placed != nil {
			held.down.Rect = rect
			held.pointsToUnits = placed.PointsToUnits
		}
	}
	for _, window := range input.LockedWindows {
		state.findPointer(window)
	}
	for index := range state.pointers {
		pointer := &state.pointers[index]
		pointer.isLocked = slices.Contains(input.LockedWindows, pointer.window)
	}
	for _, event := range input.Events {
		if event.Kind == InputEventWindowClose {
			state.forgetWindow(event.Window)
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
		pointer.isOverElement = pointer.findHit(trees).placed != nil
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

// press has the target of hit hold the button event presses, unless there is none or it is
// disabled, and appends the interaction.
func (state *Interface[I, W, M, D, T]) press(
	event InputEvent[W], hit pointerHit[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	// A button pressed again was released unseen.
	state.holds = slices.DeleteFunc(state.holds, func(hold hold[I, W]) bool { return hold.down.Button == event.Button })
	target := hit.describeTarget()
	id, ok := target.ID.Get()
	if !ok || target.IsDisabled {
		return interactions
	}
	down := Interaction[I]{
		ID: id, Kind: InteractionDown, Button: event.Button, Position: target.Position, Rect: target.Rect,
	}
	state.holds = append(state.holds, hold[I, W]{down: down, window: event.Window, pointsToUnits: hit.placed.PointsToUnits})
	return append(interactions, down)
}

// release ends the hold of the button event releases, if there is one, and appends the
// interactions: a click too, where the target of hit is what holds it.
func (state *Interface[I, W, M, D, T]) release(
	event InputEvent[W], hit pointerHit[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	index := slices.IndexFunc(state.holds, func(hold hold[I, W]) bool { return hold.down.Button == event.Button })
	if index < 0 {
		return interactions
	}
	held := state.holds[index]
	state.holds = slices.Delete(state.holds, index, index+1)
	interaction := held.down
	interaction.Kind = InteractionUp
	target := hit.describeTarget()
	id, ok := target.ID.Get()
	isClick := ok && id == held.down.ID && !target.IsDisabled
	switch {
	case isClick:
		interaction.Position = target.Position
		interaction.Rect = target.Rect
	case event.Window == held.window:
		interaction.Position = held.pointsToUnits.TransformPoint(event.Position)
	}
	interactions = append(interactions, interaction)
	if isClick {
		interaction.Kind = InteractionClick
		interactions = append(interactions, interaction)
	}
	return interactions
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

// forgetWindow lets go of window's pointer, and of what is held in it.
func (state *Interface[I, W, M, D, T]) forgetWindow(window W) {
	state.pointers = slices.DeleteFunc(state.pointers, func(pointer pointer[W]) bool { return pointer.window == window })
	state.holds = slices.DeleteFunc(state.holds, func(hold hold[I, W]) bool { return hold.window == window })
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

// hold is a target's claim on a button pressed on it.
type hold[I, W comparable] struct {
	// down is the press, with the target's rectangle as it was last laid out, and window
	// the one the button was pressed in.
	down   Interaction[I]
	window W
	// pointsToUnits is what takes the window's points to the target's screen's units.
	pointsToUnits m.Mat2x3
}
