package ui

import (
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// Interface is what of an interface lasts from one update to the next, whatever is
// declared: where each window's pointer is, which elements hold its buttons, and which has
// its focus. An update calls ApplyInput with the trees the last one laid out and, once its
// own are laid out, SettleVisualStates and SettleFocus with those, and TakeFocus with what
// the latter settled.
//
// I is the game's ID type, W what the caller names a window by, and the rest are its
// trees'. The zero Interface is ready. Only ApplyInput and TakeFocus change it, so the rest
// may be called beside each other.
type Interface[I, W comparable, M, D, T any] struct {
	// Options are set before the first call, and kept.
	Options  InterfaceOptions
	pointers []pointer[W]
	// holds are the buttons held, each by one target.
	holds []hold[I, W]
	// focuses are the windows' that have had one, and navigationHolds the navigation
	// actions held.
	focuses         []windowFocus[I, W]
	navigationHolds []navigationHold[W]
}

// ApplyInput applies input, all that happened since the last call, to trees, those last
// laid out, and appends what happened to their elements to interactions, in the order it
// did, and answers it.
//
// A press and a release are each tested where they happened. One whose pointer is in no
// window, or in one that locks it, is over nothing, and so is one on a target that is
// disabled, which takes the pointer from what lies beneath all the same.
//
// A press of a navigation action moves the focus of its window, where something has it, and
// otherwise does nothing. While the focused look is hidden it only shows it. An action held
// acts again and again, as Options say. Where the last layout moved focus, that is told of
// first.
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
	for index := range state.focuses {
		interactions = state.tellFocus(trees, &state.focuses[index], interactions)
	}
	for _, event := range input.Events {
		if event.Kind == InputEventWindowClose {
			interactions = state.forgetWindow(trees, event.Window, interactions)
			continue
		}
		pointer := state.findPointer(event.Window)
		switch event.Kind {
		case InputEventPointerEnter:
			pointer.isInside = true
		case InputEventPointerLeave:
			pointer.isInside = false
		case InputEventPointerMove:
			if event.Position != pointer.position && pointer.isInside && !pointer.isLocked {
				state.hideFocusedLook(event.Window)
			}
			pointer.position = event.Position
		case InputEventPress:
			state.hideFocusedLook(event.Window)
			pointer.position = event.Position
			interactions = state.press(event, pointer.findHit(trees), interactions)
		case InputEventRelease:
			pointer.position = event.Position
			interactions = state.release(event, pointer.findHit(trees), interactions)
		case InputEventNavigationPress:
			interactions = state.pressNavigation(trees, event, input.TimePassed, interactions)
		case InputEventNavigationRelease:
			state.releaseNavigation(event.Window, event.Action)
		}
	}
	interactions = state.repeatNavigation(trees, input.TimePassed, interactions)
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

// SettleFocus finds where focus is in trees, just laid out, once requests are met in their
// order, puts the elements that have it in the focused look where that shows, and leaves
// what it found in settled, for TakeFocus.
//
// A request for an element that none of trees that take focus declares focusable does
// nothing. An element that has focus and is no longer there, or no longer focusable, passes
// it to the nearest that navigation could move onto, or to nothing. One that is disabled
// keeps it.
func (state *Interface[I, W, M, D, T]) SettleFocus(
	trees PlacedTrees[I, W, M, D, T], requests []FocusRequest[I, W], settled *SettledFocus[I, W],
) {
	trees.requireInOrder()
	settled.windows = append(settled.windows[:0], state.focuses...)
	for _, request := range requests {
		settled.meet(trees, request)
	}
	for index := range settled.windows {
		focus := &settled.windows[index]
		focus.follow(trees)
		id, ok := focus.findID()
		if !ok || !state.showsLook(focus) {
			continue
		}
		for index := range trees {
			if placed := &trees[index]; placed.takesFocusOf(focus.window) {
				placed.Tree.addInteractionStates(id, VisualStateFlagFocused)
			}
		}
	}
}

// TakeFocus has focus be where settled says. settled then holds nothing of use but its
// capacity.
func (state *Interface[I, W, M, D, T]) TakeFocus(settled *SettledFocus[I, W]) {
	earlier := state.focuses
	state.focuses = settled.windows
	settled.windows = earlier
}

// Focused answers the ID of the element that has window's focus, and whether one does.
func (state *Interface[I, W, M, D, T]) Focused(window W) (I, bool) {
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		return focus.findID()
	}
	return *new(I), false
}

// IsPointerTaken answers whether the interface has window's pointer as the last ApplyInput
// left it: over an element, or holding a button for one.
func (state *Interface[I, W, M, D, T]) IsPointerTaken(window W) bool {
	return slices.ContainsFunc(state.pointers, func(pointer pointer[W]) bool {
		return pointer.window == window && pointer.isOverElement
	}) || slices.ContainsFunc(state.holds, func(hold hold[I, W]) bool { return hold.window == window })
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

// forgetWindow lets go of window's pointer, of its focus, and of what is held in it, and
// appends the interaction of the focus it had.
func (state *Interface[I, W, M, D, T]) forgetWindow(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		focus.focused = m.Maybe[focusedElement[I]]{}
		interactions = state.tellFocus(trees, focus, interactions)
	}
	state.pointers = slices.DeleteFunc(state.pointers, func(pointer pointer[W]) bool { return pointer.window == window })
	state.holds = slices.DeleteFunc(state.holds, func(hold hold[I, W]) bool { return hold.window == window })
	state.focuses = slices.DeleteFunc(state.focuses, func(focus windowFocus[I, W]) bool { return focus.window == window })
	state.navigationHolds = slices.DeleteFunc(state.navigationHolds, func(hold navigationHold[W]) bool { return hold.window == window })
	return interactions
}

// findFocused answers window's focus, which is valid until the next ApplyInput, nil where
// nothing has it.
func (state *Interface[I, W, M, D, T]) findFocused(window W) *windowFocus[I, W] {
	focus := findWindowFocus(state.focuses, window)
	if focus == nil || !focus.focused.Present() {
		return nil
	}
	return focus
}

// showsLook is whether the focused look shows in the window of focus.
func (state *Interface[I, W, M, D, T]) showsLook(focus *windowFocus[I, W]) bool {
	return focus.isLookShown || state.Options.AlwaysShowFocus
}

// pressNavigation has the action event presses act, and be held, where something has focus
// in its window.
func (state *Interface[I, W, M, D, T]) pressNavigation(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], timePassed time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	focus := state.findFocused(event.Window)
	if focus == nil {
		return interactions
	}
	if !event.RepeatsItself {
		state.releaseNavigation(event.Window, event.Action)
		// The update's time, which the hold is then told of, passed before the press.
		timeLeft := state.Options.focusRepeatDelay() + timePassed
		state.navigationHolds = append(state.navigationHolds, navigationHold[W]{window: event.Window, action: event.Action, timeLeft: timeLeft})
	}
	return state.navigate(trees, focus, event.Action, interactions)
}

// releaseNavigation lets go of action held in window, if it is.
func (state *Interface[I, W, M, D, T]) releaseNavigation(window W, action NavigationAction) {
	state.navigationHolds = slices.DeleteFunc(state.navigationHolds, func(hold navigationHold[W]) bool {
		return hold.window == window && hold.action == action
	})
}

// repeatNavigation has what is held for long enough, timePassed more than the last update
// knew, act again, and lets go of what is held where nothing has focus any more.
func (state *Interface[I, W, M, D, T]) repeatNavigation(
	trees PlacedTrees[I, W, M, D, T], timePassed time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	state.navigationHolds = slices.DeleteFunc(state.navigationHolds, func(hold navigationHold[W]) bool {
		return state.findFocused(hold.window) == nil
	})
	for index := range state.navigationHolds {
		hold := &state.navigationHolds[index]
		hold.timeLeft -= timePassed
		if hold.timeLeft <= 0 {
			hold.timeLeft += state.Options.focusRepeatInterval()
			if hold.timeLeft <= 0 {
				hold.timeLeft = state.Options.focusRepeatInterval()
			}
			interactions = state.navigate(trees, state.findFocused(hold.window), hold.action, interactions)
		}
	}
	return interactions
}

// navigate has action move focus, which something has, or only show the focused look where
// that is hidden.
func (state *Interface[I, W, M, D, T]) navigate(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], action NavigationAction, interactions []Interaction[I],
) []Interaction[I] {
	wasLookHidden := !state.showsLook(focus)
	focus.isLookShown = true
	if wasLookHidden {
		return interactions
	}
	focused, _ := focus.focused.Get()
	moved := trees.findNavigated(focus.window, focused, action)
	if !moved.Present() {
		return interactions
	}
	focus.focused = moved
	return state.tellFocus(trees, focus, interactions)
}

// hideFocusedLook hides the focused look in window, whose pointer is in use.
func (state *Interface[I, W, M, D, T]) hideFocusedLook(window W) {
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		focus.isLookShown = false
	}
}

// tellFocus appends the interactions of focus having moved since it was last told of.
func (state *Interface[I, W, M, D, T]) tellFocus(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], interactions []Interaction[I],
) []Interaction[I] {
	focused, hasFocused := focus.focused.Get()
	told, hasTold := focus.told.Get()
	focus.told = focus.focused
	if hasFocused == hasTold && focused.id == told.id {
		return interactions
	}
	position := state.findPointer(focus.window).position
	if hasTold {
		if placed, declared := trees.findFocusable(focus.window, told.id); placed != nil {
			told = makeFocusedElement(placed, declared)
		}
		interactions = append(interactions, told.makeInteraction(InteractionFocusOut, position))
	}
	if hasFocused {
		interactions = append(interactions, focused.makeInteraction(InteractionFocusIn, position))
	}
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

// hold is a target's claim on a button pressed on it.
type hold[I, W comparable] struct {
	// down is the press, with the target's rectangle as it was last laid out, and window
	// the one the button was pressed in.
	down   Interaction[I]
	window W
	// pointsToUnits is what takes the window's points to the target's screen's units.
	pointsToUnits m.Mat2x3
}

// navigationHold is a navigation action held.
type navigationHold[W comparable] struct {
	window W
	action NavigationAction
	// timeLeft is how long until it acts again.
	timeLeft time.Duration
}
