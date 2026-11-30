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
// trees'. The zero Interface is ready. It is not safe for concurrent use.
type Interface[I, W comparable, M, D, T any] struct {
	pointers []pointer[W]
	// holds are the buttons held, each by one target.
	holds []hold[I, W]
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
	for index := range state.holds {
		held := &state.holds[index]
		if rect, placed := trees.findElement(held.window, held.id); placed != nil {
			held.rect = rect
			held.pointsToUnits = placed.PointsToUnits
		}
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
			target, placed := pointer.findTarget(trees, input)
			interactions = state.press(event, target, placed, interactions)
		case InputEventRelease:
			pointer.position = event.Position
			target, _ := pointer.findTarget(trees, input)
			interactions = state.release(event, target, interactions)
		}
	}
	for index := range state.pointers {
		pointer := &state.pointers[index]
		_, placed := pointer.findTarget(trees, input)
		pointer.isOverElement = placed != nil
	}
	return interactions
}

// SettleVisualStates puts the elements of trees, just laid out, in the visual states
// their input gives them: pressed, for what holds a button, with what is inside it.
func (state *Interface[I, W, M, D, T]) SettleVisualStates(trees PlacedTrees[I, W, M, D, T]) {
	for index := range state.holds {
		for _, placed := range trees {
			placed.Tree.addInteractionStates(state.holds[index].id, VisualStateFlagPressed)
		}
	}
}

// AppendTakenWindows appends to windows each whose pointer the interface has as the last
// ApplyInput left it, over an element or holding a button for one, once, and answers it.
func (state *Interface[I, W, M, D, T]) AppendTakenWindows(windows []W) []W {
	for index := range state.pointers {
		pointer := &state.pointers[index]
		isTaken := pointer.isOverElement || slices.ContainsFunc(state.holds, func(hold hold[I, W]) bool {
			return hold.window == pointer.window
		})
		if isTaken {
			windows = append(windows, pointer.window)
		}
	}
	return windows
}

// press has target, of placed, hold the button event presses, unless it has no ID, as
// where there is none, or is disabled, and appends the interaction.
func (state *Interface[I, W, M, D, T]) press(
	event InputEvent[W], target Target[I], placed *PlacedTree[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	// A button pressed again was released unseen.
	state.holds = slices.DeleteFunc(state.holds, func(hold hold[I, W]) bool { return hold.button == event.Button })
	id, ok := target.ID.Get()
	if !ok || target.IsDisabled {
		return interactions
	}
	state.holds = append(state.holds, hold[I, W]{
		id:            id,
		button:        event.Button,
		window:        event.Window,
		position:      target.Position,
		rect:          target.Rect,
		pointsToUnits: placed.PointsToUnits,
	})
	return append(interactions, Interaction[I]{
		ID: id, Kind: InteractionDown, Button: event.Button, Position: target.Position, Rect: target.Rect,
	})
}

// release ends the hold of the button event releases, if there is one, and appends the
// interactions: a click too, where target is what holds it.
func (state *Interface[I, W, M, D, T]) release(
	event InputEvent[W], target Target[I], interactions []Interaction[I],
) []Interaction[I] {
	index := slices.IndexFunc(state.holds, func(hold hold[I, W]) bool { return hold.button == event.Button })
	if index < 0 {
		return interactions
	}
	held := state.holds[index]
	state.holds = slices.Delete(state.holds, index, index+1)
	interaction := Interaction[I]{
		ID: held.id, Kind: InteractionUp, Button: event.Button, Position: held.position, Rect: held.rect,
	}
	id, ok := target.ID.Get()
	isClick := ok && id == held.id && !target.IsDisabled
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
	// isInside is whether it is in the window, and isOverElement whether it was over
	// an element as the last ApplyInput ended.
	isInside      bool
	isOverElement bool
}

// findTarget answers the pointer's target in trees, as PlacedTrees.findTarget does: one
// outside its window, or in one that input says locks it, is over nothing.
func (pointer *pointer[W]) findTarget[I comparable, M, D, T any](
	trees PlacedTrees[I, W, M, D, T], input Input[W],
) (Target[I], *PlacedTree[I, W, M, D, T]) {
	if !pointer.isInside || slices.Contains(input.LockedWindows, pointer.window) {
		return Target[I]{}, nil
	}
	return trees.findTarget(pointer.window, pointer.position)
}

// hold is a target's claim on a button pressed on it.
type hold[I, W comparable] struct {
	id     I
	button PointerButton
	// window is the one the button was pressed in, and position where, in the units
	// of the target's screen.
	window   W
	position m.Vec2
	// rect is the target's rectangle as it was last laid out, and pointsToUnits what
	// takes the window's points to its screen's units.
	rect          m.Rect
	pointsToUnits m.Mat2x3
}
