package ui

import (
	"cmp"
	"fmt"
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// The defaults are what an Interface goes by unless told otherwise.
const (
	defaultDragThreshold       float32 = 4
	defaultDoubleClickTime             = 500 * time.Millisecond
	defaultFocusRepeatDelay            = 400 * time.Millisecond
	defaultFocusRepeatInterval         = 100 * time.Millisecond
	defaultScrollStep          float32 = 60
	defaultScrollGlide                 = 100 * time.Millisecond
	defaultScrollCoast                 = 500 * time.Millisecond
	defaultTextDragScrollTime          = 200 * time.Millisecond
	defaultCaretBlinkTime              = 530 * time.Millisecond
)

// shortestCoast is how far a coast goes at least, in the window's points, since a press stops it
// and does nothing else: one nobody sees is none.
const shortestCoast float32 = 1

// Interface is what of an interface lasts from one update to the next, whatever is
// declared: where each window's pointer is and what it hovers, which elements hold its
// buttons, which has its focus, which text field is edited and where its caret is, and where
// the scroll areas are. An update calls ApplyInput with the trees the last one laid out and,
// once its own are laid out, SettleVisualStates, SettleFocus and SettleTextFields with those,
// and TakeFocus with what the second settled.
//
// I is the game's ID type, W what the caller names a window by, and the rest are its
// trees'. The zero Interface is ready. Only ApplyInput, TakeFocus, KeepScrollPositions and the
// setters change it, so the rest may be called beside each other.
type Interface[I, W comparable, M, D, T any] struct {
	pointers []pointer[I, W]
	// holds are the buttons held, each by one target, the first pressed first.
	holds []hold[I, W]
	// scrolling is where the scroll areas are and glide to, and contentDrag what the left
	// button does to one of them.
	scrolling   scrollState[I]
	contentDrag contentDrag[I, W]
	// time is the input's time passed altogether, and lastClick the hold whose release
	// was the last click, until the next press.
	time      time.Duration
	lastClick m.Maybe[hold[I, W]]
	// dragThreshold and doubleClickTime are what the setters were given, zero for the
	// defaults, and longPressTime what SetLongPressTime was, zero for none.
	dragThreshold   float32
	doubleClickTime time.Duration
	longPressTime   time.Duration
	// focuses are the windows' that have had one, and navigationHolds the navigation
	// actions held.
	focuses         []windowFocus[I, W]
	navigationHolds []navigationHold[W]
	// navigatedWindow is the one navigation was used in last, absent once a pointer was.
	navigatedWindow m.Maybe[W]
	// focusKeepers are the elements that keep focus inside them.
	focusKeepers []focusKeeper[I, W]
	// alwaysShowsFocus, focusRepeatDelay and focusRepeatInterval are what the setters were
	// given, zero for the defaults.
	alwaysShowsFocus    bool
	focusRepeatDelay    time.Duration
	focusRepeatInterval time.Duration
	// scrollStep, scrollGlide, scrollCoast and scrollsInstantly are what the setters were
	// given, zero for the defaults.
	scrollStep       float32
	scrollGlide      time.Duration
	scrollCoast      time.Duration
	scrollsInstantly bool
	// edits are the text fields being edited, one a window at most, and earlierEdits what is left
	// of the editing of those that were edited earlier and still are declared.
	edits        []textFieldEdit[I, W]
	earlierEdits []textFieldEdit[I, W]
	// heldKeys are the keyboard's keys held, and pressedKey the one pressed or repeated last,
	// held or not, zero for none. pressedKeyTypesNothing is whether that types nothing for what it
	// does in a text field, until any key is released.
	heldKeys               []heldKey
	pressedKey             int32
	pressedKeyTypesNothing bool
	// caretBlinkTime, hasSteadyCaret and textDragScrollTime are what the setters were given, zero
	// for the defaults.
	caretBlinkTime     time.Duration
	hasSteadyCaret     bool
	textDragScrollTime time.Duration
	// jumpsToWordStart is what SetWordJumpToStart was given, and movesToTextEnd what
	// SetLineMoveToTextEnd was.
	jumpsToWordStart bool
	movesToTextEnd   bool
}

// SetDragThreshold sets how far the pointer moves from where a button was pressed, in the
// window's points, before it drags an element or content, and how far apart the presses of
// a double click may be. Zero is 4. A threshold below zero, infinite or NaN panics.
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

// SetLongPressTime sets how long a button is held on a target, the pointer kept within the drag
// threshold of where it was pressed, until it is a long press: InteractionLongPress is told, and
// its release is no click. Every button's hold of the pointer's may become one, whatever
// device drives the pointer, so a game sets it while the player plays by touch. Zero, the
// default, turns long presses off. A time below zero panics.
func (state *Interface[I, W, M, D, T]) SetLongPressTime(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: a long press cannot take %v", duration))
	}
	state.longPressTime = duration
}

// SetAlwaysShowFocus keeps the focused look showing, with true, which otherwise hides while
// the pointer is in use.
func (state *Interface[I, W, M, D, T]) SetAlwaysShowFocus(alwaysShowFocus bool) {
	state.alwaysShowsFocus = alwaysShowFocus
}

// SetFocusRepeatDelay sets how long a navigation action is held until it acts again. Zero is
// 400 ms. A delay below zero panics.
func (state *Interface[I, W, M, D, T]) SetFocusRepeatDelay(delay time.Duration) {
	if delay < 0 {
		panic(fmt.Sprintf("ui: focus cannot repeat after %v", delay))
	}
	state.focusRepeatDelay = delay
}

// SetFocusRepeatInterval sets how long after an action held has acted again it does so once
// more, once an update at most. Zero is 100 ms. An interval below zero panics.
func (state *Interface[I, W, M, D, T]) SetFocusRepeatInterval(interval time.Duration) {
	if interval < 0 {
		panic(fmt.Sprintf("ui: focus cannot repeat every %v", interval))
	}
	state.focusRepeatInterval = interval
}

// SetScrollStep sets how far a notch of a wheel, or a direction of navigation, scrolls, in the
// window's points. Zero is 60. A step below zero, infinite or NaN panics.
func (state *Interface[I, W, M, D, T]) SetScrollStep(points float32) {
	if points < 0 {
		panic(fmt.Sprintf("ui: a notch cannot scroll %v points", points))
	}
	state.scrollStep = requireFinite("SetScrollStep", points)
}

// SetScrollGlide sets how long a scroll area glides to where a notch of a wheel or
// Tree.ScrollIntoView sends it. Zero is 100 ms. A time below zero panics.
func (state *Interface[I, W, M, D, T]) SetScrollGlide(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: a scroll area cannot glide for %v", duration))
	}
	state.scrollGlide = duration
}

// SetScrollCoast sets how long content coasts once a drag of it is released. Zero is 500 ms. A
// time below zero panics.
func (state *Interface[I, W, M, D, T]) SetScrollCoast(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: content cannot coast for %v", duration))
	}
	state.scrollCoast = duration
}

// SetInstantScroll has a scroll area, with true, be at once where it would otherwise glide to,
// and stay where a drag of its content is released.
func (state *Interface[I, W, M, D, T]) SetInstantScroll(scrollsInstantly bool) {
	state.scrollsInstantly = scrollsInstantly
}

// SetCaretBlinkTime sets how long a text field's caret shows, and then hides, in turn. Zero is
// 530 ms. A time below zero panics.
func (state *Interface[I, W, M, D, T]) SetCaretBlinkTime(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: a caret cannot blink every %v", duration))
	}
	state.caretBlinkTime = duration
}

// SetSteadyCaret has a text field's caret show all the time, with true, and not blink.
func (state *Interface[I, W, M, D, T]) SetSteadyCaret(hasSteadyCaret bool) {
	state.hasSteadyCaret = hasSteadyCaret
}

// SetTextDragScrollTime sets how long the text of a field, selected in by a drag, takes to be moved as
// far as the pointer is past the field's side. Zero is 200 ms. A time below zero panics.
func (state *Interface[I, W, M, D, T]) SetTextDragScrollTime(duration time.Duration) {
	if duration < 0 {
		panic(fmt.Sprintf("ui: a drag cannot scroll text in %v", duration))
	}
	state.textDragScrollTime = duration
}

// SetWordJumpToStart has a move or a deletion forward by a word in a text field go to where the
// next word starts, with true, as Windows has it, and otherwise to where a word ends. One backward
// goes to where a word starts.
func (state *Interface[I, W, M, D, T]) SetWordJumpToStart(jumpsToWordStart bool) {
	state.jumpsToWordStart = jumpsToWordStart
}

// SetLineMoveToTextEnd has a move up from the first line in a text field go to the text's start, with
// true, and one down from the last line to its end, as macOS has it, and otherwise nowhere.
func (state *Interface[I, W, M, D, T]) SetLineMoveToTextEnd(movesToTextEnd bool) {
	state.movesToTextEnd = movesToTextEnd
}

// ApplyInput applies input, all that happened since the last call, to trees, those last
// laid out, and appends what happened to their elements to interactions, in the order it
// did, and answers it. measurer is what text fields measure their text with, which is not kept
// past the call.
//
// A press and a release are each tested where they happened. One whose pointer is in no
// window, or in one that locks it, is over nothing, and so is one on a target that is
// disabled, which takes the pointer from what lies beneath all the same. Movement is handled
// once, where the pointer is after it all: what is hovered then, what is dragged, and whether a
// hold is still near enough to where it was pressed to become a long press, as SetLongPressTime
// says, which is told of as the update ends, or as the button is released, whose release is
// then no click. A hold lost without a release, or by a made-up one, ends with InteractionCancel.
//
// Nothing tells of a window's loss of the keys: the caller then releases all that is held, the
// buttons and the actions by made-up releases.
//
// A press of a navigation action moves the focus of its window, where something has it, and
// otherwise does nothing. While the focused look is hidden it only shows it, unless what has
// focus is a text field being edited; NavigationDismiss and the pages act at once. An action held
// moves focus again and again, as SetFocusRepeatDelay and SetFocusRepeatInterval say.
// NavigationPress is held as a button is, and clicks where what it pressed still has focus as it
// is released. A click by the
// pointer moves the window's focus onto what it clicked, where something has it and
// navigation could move it there. Where the last layout moved focus, that is told of first.
//
// A direction what has focus is adjustable along is told of as InteractionAdjust instead, and one
// along which it is a scroll area with somewhere to go, with nothing inside it that focus could
// move onto, scrolls it by a step of the wheel. What focus does move onto by navigation is brought
// into view, as Tree.ScrollIntoView does, and so is what has it as its look is shown, and what
// Element.KeepFocusInside had focus move to in the last layout. InputEventNavigationScroll scrolls, along each axis, the
// innermost scroll area around focus, or with it, that is not disabled and has content that does
// not show, at its end too. A page goes to the one it would along Y, or along X where there is
// none, and glides, as a step does.
//
// A wheel's or a touchpad's scroll goes from the topmost element under the pointer upwards to
// the first that scrolls that way, is not disabled and has somewhere to go, from where a glide
// of it is headed, along each axis on its own. Notches glide to where they lead, and points are
// there at once, ending a glide where it is. A notch down or up that no element scrolls along Y
// for goes to the first that scrolls along X, unless any from the topmost upwards that is not
// disabled has something to scroll along Y. Both end a coast where it is. Glides and coasts go on
// by the time that passed, before anything else of the update happens.
//
// The left button pressed on what an element of DragScroll scrolls has the pointer until its
// release, and drags the content as that says, its movement handled as any drag's. One lost, as a
// hold is, ends with no coast.
//
// The left button held on a part of a scrollbar moves its thumb, as ScrollbarX says, ending the
// area's glides along it, and drags no content. A press on one that stops a coast holds it too.
//
// A text field is edited from a left press on it, which places the caret, or from NavigationPress
// clicking it, with the caret at the end of its text, until EditingActionEnter, which submits, as does
// NavigationPress while the field has focus; EditingActionCancel or NavigationDismiss, which then
// dismisses nothing; a press anywhere else in its window; focus moving in its window; or the field
// being disabled or no longer in the trees. A made-up release ends no editing. What is typed
// goes in at the caret, or in place of what is selected, but for control characters and line
// breaks, and for what a key that does anything else in the field types. EditingActionEnter breaks the
// line of a field that is Element.Multiline, where Element.SubmitOnEnter does not say otherwise, and
// NavigationPress then ends the editing of it alone. Each change is told of
// with the new text, the first of an update a change of the text the trees show, and each after it
// of the one before. A press of NavigationPress or of a key that ends the editing does nothing more
// until it is released, and a key held as the editing starts neither types nor edits until it is. A
// key pressed while a field of its window is edited presses no action but those that end the editing,
// as NavigationAction.ActsWhileTyping says, until it is released, the editing over by then or not, and
// none at all where it PrintsOrEdits.
//
// The left button pressed in a text field selects from there up to where the pointer is moved, for
// as long as the field holds it and no key moves the caret or changes the text. Past a side of the
// field it selects on by the time that passes, as SetTextDragScrollTime says: to the left and the right,
// or in a field that is Element.Multiline up and down. The second press of a double click selects a word, and
// each press soon after the line, a drag then going on by words or lines, and with
// InputEvent.IsShiftHeld a press extends what is selected in a field that is edited. A field's release
// is a click all the same.
//
// A click, by any button, puts focus on a text field even where nothing has it. Once editing the
// field ends, focus a click gave it goes back to what had it before, or to nothing, unless it
// has moved since or that element is gone.
func (state *Interface[I, W, M, D, T]) ApplyInput(
	trees PlacedTrees[I, W, M, D, T], input Input[W], measurer M, interactions []Interaction[I],
) []Interaction[I] {
	trees.requireInOrder()
	state.time += input.TimePassed
	state.stepGlides(trees, input.TimePassed)
	for index := range state.holds {
		state.holds[index].follow(trees)
	}
	for index := range state.edits {
		state.edits[index].follow(trees)
	}
	for _, window := range input.LockedWindows {
		state.findPointer(window)
	}
	for index := range state.pointers {
		pointer := &state.pointers[index]
		pointer.isLocked = slices.Contains(input.LockedWindows, pointer.window)
	}
	for index := range state.focuses {
		focus := &state.focuses[index]
		if focus.isTakenByKeeper {
			focus.isTakenByKeeper = false
			state.scrollToFocus(trees, focus)
		}
		interactions = state.tellFocus(trees, focus, interactions)
	}
	interactions = state.cancelHolds(func(held hold[I, W]) bool {
		isPointerLocked := !held.isByNavigation && slices.Contains(input.LockedWindows, held.window)
		return isPointerLocked || trees.isDisabled(held.window, held.id, held.part)
	}, interactions)
	for index := len(state.edits) - 1; index >= 0; index-- {
		edit := &state.edits[index]
		if _, declared := trees.findEnabledTextField(edit.window, edit.id); declared == nil {
			interactions = state.endEditing(trees, edit.window, interactions)
		}
	}
	for index := len(state.earlierEdits) - 1; index >= 0; index-- {
		if edit := &state.earlierEdits[index]; edit.isCaretAtEnd || !edit.follow(trees) {
			state.earlierEdits = slices.Delete(state.earlierEdits, index, index+1)
		}
	}
	for index := range trees {
		placed := &trees[index]
		for _, request := range placed.Tree.textFieldRequests {
			interactions = state.meetTextFieldRequest(trees, placed.Window, request, measurer, interactions)
		}
		placed.Tree.clearTextFieldRequests()
	}
	isLocked := slices.ContainsFunc(input.LockedWindows, state.contentDrag.isHeldIn)
	if id, ok := state.contentDrag.draggedID.Get(); isLocked || ok && trees.isScrollAreaDisabled(id) {
		state.contentDrag.end()
	}
	for _, event := range input.Events {
		switch event.Kind {
		case InputEventWindowClose:
			interactions = state.closeWindow(trees, event.Window, interactions)
			continue
		case InputEventRelease:
			if event.IsMadeUp {
				interactions = state.loseButton(event.Button, interactions)
				continue
			}
		case InputEventKeyRelease:
			state.releaseKey(event.Key)
			continue
		case InputEventKeyPress:
			interactions = state.pressKey(trees, event, measurer, interactions)
			continue
		case InputEventText:
			interactions = state.typeCharacter(trees, event, measurer, interactions)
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
			interactions = state.press(trees, event, pointer.findHit(trees), measurer, interactions)
		case InputEventRelease:
			pointer.position = event.Position
			if event.Button == ButtonLeft {
				interactions = state.releaseContent(trees, input.TimePassed, interactions)
			}
			interactions = state.release(trees, event, pointer.findHit(trees), input.TimePassed, measurer, interactions)
		case InputEventNavigationPress:
			interactions = state.pressNavigation(trees, event, input.TimePassed, interactions)
		case InputEventNavigationRelease:
			state.releaseNavigation(event.Window, event.Action)
			switch {
			case event.Action != NavigationPress:
			case event.IsMadeUp:
				interactions = state.cancelFocused(event.Window, interactions)
			default:
				interactions = state.releaseFocused(trees, event.Window, interactions)
			}
		case InputEventNavigationScroll:
			state.scrollAroundFocus(trees, event)
		case InputEventScroll:
			// A move alone tells where the pointer is, and hides the focused look.
			state.scroll(event, pointer.findHitAt(trees, event.Position))
		}
	}
	interactions = state.repeatNavigation(trees, input.TimePassed, interactions)
	for index := range state.pointers {
		pointer := &state.pointers[index]
		hit := pointer.findHit(trees)
		pointer.isOverElement = hit.placed != nil
		target := hit.describeTarget()
		interactions = pointer.hover(&hit, target, trees, interactions)
		if state.contentDrag.isHeldIn(pointer.window) {
			interactions = state.dragContent(trees, pointer.position, input.TimePassed, interactions)
		}
		interactions = state.dragHolds(trees, pointer.window, pointer.position, target.ID, input.TimePassed, measurer, interactions)
	}
	state.pointers = slices.DeleteFunc(state.pointers, func(pointer pointer[I, W]) bool { return pointer.isClosed })
	return interactions
}

// KeepEditedFieldClear shows the text field edited in window, as trees were just laid out,
// clear of covered: the part of window, in its points, that something over the trees covers,
// as an on-screen keyboard does. Across covered, what lies below its top is covered.
//
// The scroll areas around the field first scroll it above covered, as Tree.ScrollIntoView has
// them show it, gliding there or moved at once. Where it would still reach into covered once
// they are there, the root it is in is moved up by what is left, and everything in the root is
// placed anew, unless the root is Element.CoverScreen, which never moves. A field clear of covered
// already, beside it or above it, moves nothing, nor does an empty covered.
//
// It is called for each window with a field edited after SettleScrollPositions and before
// SettleVisualStates, in every update, so that the root lies where it is laid out once editing
// ends or nothing covers the field.
func (state *Interface[I, W, M, D, T]) KeepEditedFieldClear(trees PlacedTrees[I, W, M, D, T], window W, covered m.Rect) {
	edit := state.findEdit(window)
	if edit == nil {
		return
	}
	if placed, declared := trees.findEnabledTextField(window, edit.id); declared != nil && placed.TakesPointer {
		declared.keepClearOf(placed.PointsToUnits.TransformRect(covered))
	}
}

// SettleVisualStates puts the elements of trees, just laid out, in the visual states
// their input gives them, each with what is inside it: hovered, for the target under a
// window's pointer in these trees, unless it is disabled, and pressed, for what holds a
// button.
//
// The same hit tests find the shapes Element.Cursor gives the windows' pointers, which it
// appends to cursorShapes, at most one a window, and answers. While an element holds a
// button of the pointer's in the window the shape is that over it, the first pressed of
// several, wherever the pointer is, and the last it had where trees no longer declare it.
// Otherwise it is that over the topmost element under the pointer.
func (state *Interface[I, W, M, D, T]) SettleVisualStates(
	trees PlacedTrees[I, W, M, D, T], cursorShapes []WindowCursorShape[W],
) []WindowCursorShape[W] {
	for index := range state.pointers {
		pointer := &state.pointers[index]
		hit := pointer.findHit(trees)
		target := hit.describeTarget()
		if id, ok := target.findEnabledID(); ok {
			trees.addInteractionStates(id, target.Part, VisualStateFlagHovered)
		}
		if shape, ok := state.findCursorShape(pointer.window, hit.topmost, trees).Get(); ok {
			cursorShapes = append(cursorShapes, WindowCursorShape[W]{Window: pointer.window, Shape: shape})
		}
	}
	for index := range state.holds {
		held := &state.holds[index]
		trees.addInteractionStates(held.id, held.part, VisualStateFlagPressed)
	}
	return cursorShapes
}

// SettleFocus finds where focus is in trees, just laid out, once what keeps focus inside it
// and what does no longer have moved it, as Element.KeepFocusInside says, and then requests
// are met in their order, puts the elements that have it in the focused look where that
// shows, and leaves what it found in settled, for TakeFocus.
//
// A request for an element that none of trees that take focus declares focusable does
// nothing. An element that has focus and is no longer there, or no longer focusable, passes
// it to the nearest that navigation could move onto, or to nothing but what keeps focus
// inside it, where there is such an element; but from a text field that was edited, focus a
// click gave it goes back, as ApplyInput says. One that is disabled keeps it.
func (state *Interface[I, W, M, D, T]) SettleFocus(
	trees PlacedTrees[I, W, M, D, T], requests []FocusRequest[I, W], settled *SettledFocus[I, W],
) {
	trees.requireInOrder()
	settled.windows = append(settled.windows[:0], state.focuses...)
	settled.keepers = append(settled.keepers[:0], state.focusKeepers...)
	settled.settleKeepers(trees)
	for _, request := range requests {
		settled.meet(trees, request)
	}
	for index := range settled.windows {
		focus := &settled.windows[index]
		if edit := state.findEdit(focus.window); edit != nil {
			if _, declared := trees.findTextField(focus.window, edit.id); declared == nil {
				focus.goBackFrom(trees, edit.id)
			}
		}
		focus.follow(trees, findInnermostKeeper(settled.keepers, focus.window))
		if id, ok := focus.findID(); ok && state.showsLook(focus) {
			trees.addFocusStates(focus.window, id, VisualStateFlagFocused)
		}
	}
}

// SettleTextFields puts the text fields of trees that are edited, once SettleVisualStates and
// SettleFocus have settled the states of these, in VisualStateFlagEditing with what is inside
// them, and finds how each shows its text, its selection and its caret, which are measured with
// measurer. Text that does not fit in the field is moved just far enough from where it was to show
// the caret, and lies as a label's does once the field is edited no more. One that is
// Element.Multiline is scrolled as far as that takes, at once, where the player has typed or moved the
// caret since, by the ScrollPositions its tree was laid out by, which the Interface is then to keep.
// The caret blinks as SetCaretBlinkTime says, solid from the moment the player types or moves it.
func (state *Interface[I, W, M, D, T]) SettleTextFields(trees PlacedTrees[I, W, M, D, T], measurer M) {
	blinkTime := cmp.Or(state.caretBlinkTime, defaultCaretBlinkTime)
	for index := range state.edits {
		edit := &state.edits[index]
		placed, declared := trees.findEnabledTextField(edit.window, edit.id)
		if declared == nil {
			continue
		}
		trees.addFocusStates(edit.window, edit.id, VisualStateFlagEditing)
		isCaretShown := state.hasSteadyCaret || (state.time-edit.activeTime)/blinkTime%2 == 0
		selection := trees.findRequestedSelection(edit.window, edit.id).Or(edit.selection)
		selection = selection.cutTo(declared.textField.text.findText())
		unitsPerPoint := float32(1)
		if placed.TakesPointer {
			unitsPerPoint = placed.findUnitsPerPoint(axisX)
		}
		isCaretMoved := edit.isCaretMoved || selection.caret != edit.shownCaret
		declared.settleEdit(measurer, selection, edit.scroll, unitsPerPoint, isCaretShown, isCaretMoved)
	}
}

// TakeFocus has focus be where settled says. settled then holds nothing of use but its
// capacity.
func (state *Interface[I, W, M, D, T]) TakeFocus(settled *SettledFocus[I, W]) {
	earlier := state.focuses
	state.focuses = settled.windows
	settled.windows = earlier
	earlierKeepers := state.focusKeepers
	state.focusKeepers = settled.keepers
	settled.keepers = earlierKeepers
	// No ID of a keeper gone is kept.
	clear(settled.keepers)
}

// Focused answers the ID of the element that has window's focus, and whether one does.
func (state *Interface[I, W, M, D, T]) Focused(window W) (I, bool) {
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		return focus.findID()
	}
	return *new(I), false
}

// Editing answers the ID of the text field of window that is edited, and whether one is.
func (state *Interface[I, W, M, D, T]) Editing(window W) (I, bool) {
	if edit := state.findEdit(window); edit != nil {
		return edit.id, true
	}
	return *new(I), false
}

// Selection answers where in the text of the text field with id, as the last ApplyInput left it,
// what is selected reaches from and to, in bytes, and whether the field is edited. The caret is at
// to, as Tree.SetSelection puts it: before from where the player selects backwards, so min and max
// of the two cut the text, and at from while nothing is selected.
func (state *Interface[I, W, M, D, T]) Selection(id I) (from, to int, isEdited bool) {
	index := slices.IndexFunc(state.edits, func(edit textFieldEdit[I, W]) bool { return edit.id == id })
	if index < 0 {
		return 0, 0, false
	}
	selection := state.edits[index].selection.cutTo(state.edits[index].text)
	return selection.otherEnd, selection.caret, true
}

// AppendEditedWindows appends to windows those in which a text field is edited, each once, and
// answers it.
func (state *Interface[I, W, M, D, T]) AppendEditedWindows(windows []W) []W {
	for index := range state.edits {
		windows = append(windows, state.edits[index].window)
	}
	return windows
}

// FocusInUse answers the ID of the element that has focus in the window navigation was used in
// last, and whether there is one and no pointer was moved or pressed since, in whichever window.
// Its focused look then shows. A tooltip is for it, and otherwise for what the pointer is on.
func (state *Interface[I, W, M, D, T]) FocusInUse() (I, bool) {
	if window, ok := state.navigatedWindow.Get(); ok {
		return state.Focused(window)
	}
	return *new(I), false
}

// IsPointerTaken answers whether the interface has window's pointer as the last ApplyInput
// left it: over an element, holding a button for one, or with the left button pressed on what
// one of DragScroll scrolls. What NavigationPress holds takes no pointer.
func (state *Interface[I, W, M, D, T]) IsPointerTaken(window W) bool {
	return slices.ContainsFunc(state.pointers, func(pointer pointer[I, W]) bool {
		return pointer.window == window && pointer.isOverElement
	}) || slices.ContainsFunc(state.holds, func(hold hold[I, W]) bool {
		return hold.window == window && !hold.isByNavigation
	}) || state.contentDrag.isHeldIn(window)
}

// ReadScrollPositions has positions be where the scroll areas are, for the trees declared next
// to be laid out by. It changes nothing of the Interface, as laying out by them does not.
func (state *Interface[I, W, M, D, T]) ReadScrollPositions(positions *ScrollPositions[I]) {
	positions.readFrom(&state.scrolling, state.findGlideTime())
}

// KeepScrollPositions keeps what a layout by positions, which ReadScrollPositions filled,
// changed of where the scroll areas are and glide to. positions is then read anew.
func (state *Interface[I, W, M, D, T]) KeepScrollPositions(positions *ScrollPositions[I]) {
	for id, position := range positions.changed {
		state.scrolling.setPosition(id, position)
	}
	earlier := state.scrolling.glides
	state.scrolling.glides = positions.glides
	positions.glides = earlier
}

// press has the target of hit hold the button event presses, unless there is none, it is
// disabled or the press stops a coast and is on no scrollbar, and appends the interaction. Editing a
// text field elsewhere in the window ends first, and editing the target, if the left button is
// pressed on one, starts, and that places its caret or selects. Pressed on a part of a scrollbar it
// takes hold of the thumb.
func (state *Interface[I, W, M, D, T]) press(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], hit pointerHit[I, W, M, D, T], measurer M,
	interactions []Interaction[I],
) []Interaction[I] {
	// A button pressed again was released unseen.
	interactions = state.cancelHolds(func(held hold[I, W]) bool { return held.isOfButton(event.Button) }, interactions)
	earlierClick := state.lastClick
	state.lastClick = m.Maybe[hold[I, W]]{}
	target := hit.describeTarget()
	id, ok := target.findEnabledID()
	if edit := state.findEdit(event.Window); edit != nil && !(ok && id == edit.id) {
		interactions = state.endEditing(trees, event.Window, interactions)
	}
	isCoastStopped := state.stopCoasts(hit.topmost)
	isOnPart := target.Part != PartNone
	isHeld := ok && (!isCoastStopped || isOnPart)
	if event.Button == ButtonLeft {
		state.contentDrag.end()
		if !(isHeld && (hit.target.isDraggable || hit.target.textField != nil || isOnPart)) {
			state.contentDrag.press(event.Window, event.Position, hit.topmost)
		}
	}
	if !isHeld {
		return interactions
	}
	pressed := makeFollowedElement(hit.placed, hit.target)
	held := hold[I, W]{
		followedElement: pressed,
		down:            pressed.makeInteraction(InteractionDown, event.Button, event.Position),
		window:          event.Window,
		pressPoint:      event.Position,
		pressTime:       state.time,
		isDraggable:     hit.target.isDraggable,
		cursor:          hit.target.findCursorShape(),
	}
	if held.movesThumb() {
		state.grabThumb(&held, hit)
	}
	interactions = state.addHold(held, earlierClick, interactions)
	if event.Button == ButtonLeft && !isOnPart {
		extends := event.IsShiftHeld && state.findEdit(event.Window) != nil
		interactions = state.startEditing(trees, event.Window, id, interactions)
		if edit := state.findEdit(event.Window); edit != nil {
			state.selectByPress(trees, edit, hit, state.holds[len(state.holds)-1].clickCount, extends, measurer)
		}
	}
	return interactions
}

// addHold adds held, whose press comes next after earlierClick, if there was one, counts its
// click, and appends the interaction of its press.
func (state *Interface[I, W, M, D, T]) addHold(
	held hold[I, W], earlierClick m.Maybe[hold[I, W]], interactions []Interaction[I],
) []Interaction[I] {
	held.clickCount = 1
	earlier, isLater := earlierClick.Get()
	if isLater && earlier.isOn(held.id, held.part) && earlier.down.Button == held.down.Button &&
		earlier.window == held.window && earlier.isByNavigation == held.isByNavigation &&
		held.pressTime-earlier.pressTime <= cmp.Or(state.doubleClickTime, defaultDoubleClickTime) &&
		held.pressPoint.Distance(earlier.pressPoint) <= state.findDragThreshold() {
		held.clickCount = earlier.clickCount + 1
	}
	state.holds = append(state.holds, held)
	return append(interactions, held.down)
}

// release ends the hold of the button event releases, if there is one, and appends the
// interactions: a long press, where it has become one by now, the end of its drag, or a
// click, where the target of hit is what holds it and it is no long press, and the second of
// two is a double one. A click moves focus onto the target, where
// something has the window's, or the target is a text field, and navigation could.
func (state *Interface[I, W, M, D, T]) release(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], hit pointerHit[I, W, M, D, T], timePassed time.Duration, measurer M,
	interactions []Interaction[I],
) []Interaction[I] {
	index := slices.IndexFunc(state.holds, func(hold hold[I, W]) bool { return hold.isOfButton(event.Button) })
	if index < 0 {
		return interactions
	}
	held := state.holds[index]
	state.holds = slices.Delete(state.holds, index, index+1)
	target := hit.describeTarget()
	// A release names whichever window the system says it is in.
	point := state.findPointer(held.window).position
	interactions = state.followPointer(trees, &held, point, target.ID, InteractionDragEnd, timePassed, measurer, interactions)
	interaction := held.makeInteraction(InteractionUp, point)
	id, ok := target.findEnabledID()
	isClick := !held.isDragging && !held.isLongPress && ok && held.isOn(id, target.Part)
	if !isClick {
		return append(interactions, interaction)
	}
	interaction.Position = target.Position
	interaction.Rect = target.Rect
	interactions = state.tellClick(held, interaction, interactions)
	window := hit.placed.Window
	isTextField := hit.target.textField != nil
	focus := findOrAddWindowFocus(&state.focuses, window)
	earlier := focus.focused
	if !earlier.Present() && !isTextField || !hit.placed.isNavigable(hit.target, findInnermostKeeper(state.focusKeepers, window)) {
		return interactions
	}
	focus.focused = m.Some(makeFollowedElement(hit.placed, hit.target))
	interactions = state.tellFocus(trees, focus, interactions)
	if focused, hadFocus := earlier.Get(); !hadFocus || focused.id != id {
		focus.isByClick = true
		focus.beforeClick = earlier
	}
	return interactions
}

// tellClick appends up, the interaction of the release of held, and those of its click.
func (state *Interface[I, W, M, D, T]) tellClick(
	held hold[I, W], up Interaction[I], interactions []Interaction[I],
) []Interaction[I] {
	click := up
	click.Kind = InteractionClick
	interactions = append(interactions, up, click)
	state.lastClick = m.Some(held)
	if held.clickCount%2 == 0 {
		click.Kind = InteractionDoubleClick
		interactions = append(interactions, click)
	}
	return interactions
}

// dragHolds has what is held in window follow its pointer, at point, over dropTarget, as the
// update ends, timePassed later, and appends the interactions.
func (state *Interface[I, W, M, D, T]) dragHolds(
	trees PlacedTrees[I, W, M, D, T], window W, point m.Vec2, dropTarget m.Maybe[I], timePassed time.Duration, measurer M,
	interactions []Interaction[I],
) []Interaction[I] {
	for index := range state.holds {
		held := &state.holds[index]
		if held.window != window {
			continue
		}
		interactions = state.followPointer(trees, held, point, dropTarget, InteractionDrag, timePassed, measurer, interactions)
	}
	return interactions
}

// followPointer has held follow the pointer of its window to point, over dropTarget,
// timePassed after the last update, and appends the interactions: a thumb held moves, text is
// selected by a drag, a hold kept near its press long enough is a long press, one past the drag
// threshold begins a drag, and a drag that is on is told of by kind.
func (state *Interface[I, W, M, D, T]) followPointer(
	trees PlacedTrees[I, W, M, D, T], held *hold[I, W], point m.Vec2, dropTarget m.Maybe[I], kind InteractionKind,
	timePassed time.Duration, measurer M, interactions []Interaction[I],
) []Interaction[I] {
	state.moveThumb(trees, held, point)
	state.selectByDrag(trees, held, point, timePassed, measurer)
	held.isPastThreshold = held.isPastThreshold || point.Distance(held.pressPoint) > state.findDragThreshold()
	interactions = held.pressLong(point, state.time, state.longPressTime, interactions)
	interactions = held.startDrag(point, dropTarget, interactions)
	return held.tellDrag(kind, point, dropTarget, interactions)
}

// grabThumb has held, the left button pressed on a part of a scrollbar, the target of hit, hold its
// thumb from there on: where it is or, on the track, with its middle brought to the pointer.
func (state *Interface[I, W, M, D, T]) grabThumb(held *hold[I, W], hit pointerHit[I, W, M, D, T]) {
	axis := held.part.axis()
	area := hit.target.findScrolledArea()
	room := area.findThumbRoom(axis)
	held.thumbPointer = [2]float32{hit.position.X, hit.position.Y}[axis]
	if held.part.isTrack() {
		held.thumbGrab = room.thumbLength / 2
		state.scrollThumbTo(held, room)
		return
	}
	// It stays where a glide has got to, which is not where it was drawn.
	state.scrolling.glides.stop(held.id, 1<<axis)
	held.thumbGrab = held.thumbPointer - room.start - room.findThumbOffset(state.scrolling.positions[held.id][axis])
}

// moveThumb has the thumb held, if one is, follow the pointer along its track to point of the
// window.
func (state *Interface[I, W, M, D, T]) moveThumb(trees PlacedTrees[I, W, M, D, T], held *hold[I, W], point m.Vec2) {
	if !held.movesThumb() {
		return
	}
	axis := held.part.axis()
	position := held.pointsToUnits.TransformPoint(point)
	pointer := [2]float32{position.X, position.Y}[axis]
	if pointer == held.thumbPointer {
		return
	}
	if found, _ := trees.findElement(held.window, held.id, held.part); found != nil {
		held.thumbPointer = pointer
		state.scrollThumbTo(held, found.findScrolledArea().findThumbRoom(axis))
	}
}

// scrollThumbTo scrolls the area whose thumb is held to where the pointer, in room, has it.
func (state *Interface[I, W, M, D, T]) scrollThumbTo(held *hold[I, W], room thumbRoom) {
	if position, ok := room.findPosition(held.thumbPointer - held.thumbGrab); ok {
		state.scrolling.moveTo(held.id, held.part.axis(), position)
	}
}

// isThumbHeld is whether the thumb of the scrollbar along an axis of the area with id is held.
func (state *Interface[I, W, M, D, T]) isThumbHeld(id I, axis axis) bool {
	return slices.ContainsFunc(state.holds, func(held hold[I, W]) bool {
		return held.movesThumb() && held.id == id && held.part.axis() == axis
	})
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

// loseButton ends what button of the pointer holds, whose release is made up, and appends the
// interactions.
func (state *Interface[I, W, M, D, T]) loseButton(button PointerButton, interactions []Interaction[I]) []Interaction[I] {
	if button == ButtonLeft {
		state.contentDrag.end()
	}
	return state.cancelHolds(func(held hold[I, W]) bool { return held.isOfButton(button) }, interactions)
}

// dragContent has the left button, pressed on content, drag it to the pointer, at point of the
// window timePassed later, once there is content it can drag, and appends the interactions of
// what held the button until then.
func (state *Interface[I, W, M, D, T]) dragContent(
	trees PlacedTrees[I, W, M, D, T], point m.Vec2, timePassed time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	drag := &state.contentDrag
	earlierPoint := drag.speed.point
	drag.speed.follow(point, timePassed)
	if !drag.draggedID.Present() {
		drag.draggedID = state.findDraggedArea(trees, point)
		if !drag.draggedID.Present() {
			return interactions
		}
		earlierPoint = drag.pressPoint
		interactions = state.cancelHolds(func(held hold[I, W]) bool { return held.isOfButton(ButtonLeft) }, interactions)
	}
	id, _ := drag.draggedID.Get()
	if placed, declared := trees.findScrollArea(drag.window, id); declared != nil {
		movement := placed.findMovement(earlierPoint, point)
		for _, axis := range [2]axis{axisX, axisY} {
			state.scrolling.moveBy(id, axis, -movement[axis], declared.scrollArea().furthest[axis])
		}
	}
	return interactions
}

// findDraggedArea answers the ID of the area whose content the left button, pressed on that of
// several, begins to drag with the pointer at point of the window, absent where it drags none yet.
func (state *Interface[I, W, M, D, T]) findDraggedArea(trees PlacedTrees[I, W, M, D, T], point m.Vec2) m.Maybe[I] {
	drag := &state.contentDrag
	for _, isLesserAxis := range [2]bool{false, true} {
		for _, id := range drag.areaIDs {
			placed, declared := trees.findScrollArea(drag.window, id)
			if declared == nil || trees.isScrollAreaDisabled(id) {
				continue
			}
			points := placed.findMovement(drag.pressPoint, point)
			points[axisX] /= placed.findUnitsPerPoint(axisX)
			points[axisY] /= placed.findUnitsPerPoint(axisY)
			axis := axisX
			if (findAbsolute(points[axisY]) > findAbsolute(points[axisX])) != isLesserAxis {
				axis = axisY
			}
			isPast := findAbsolute(points[axis]) > state.findDragThreshold()
			if isPast && declared.scrollArea().canMove(axis, state.scrolling.positions[id][axis], -points[axis]) {
				return m.Some(id)
			}
		}
	}
	return m.Maybe[I]{}
}

// releaseContent ends the left button's press on content, if it is pressed on any, where the
// pointer is timePassed later, with content it drags coasting on, and appends the interactions.
func (state *Interface[I, W, M, D, T]) releaseContent(
	trees PlacedTrees[I, W, M, D, T], timePassed time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	drag := &state.contentDrag
	if !drag.isHeldIn(drag.window) {
		return interactions
	}
	// A release names whichever window the system says it is in.
	interactions = state.dragContent(trees, state.findPointer(drag.window).position, timePassed, interactions)
	if id, ok := drag.draggedID.Get(); ok {
		state.startCoast(trees, id)
	}
	drag.end()
	return interactions
}

// startCoast has the content of the area with id, which is dragged, go on as fast as the pointer
// moves, slowing down evenly, along each axis along which it can.
func (state *Interface[I, W, M, D, T]) startCoast(trees PlacedTrees[I, W, M, D, T], id I) {
	placed, declared := trees.findScrollArea(state.contentDrag.window, id)
	if declared == nil {
		return
	}
	duration := state.findCoastTime()
	position := state.scrolling.positions[id]
	speed := placed.findMovement(m.Vec2{}, state.contentDrag.speed.perSecond())
	for _, axis := range [2]axis{axisX, axisY} {
		// What slows down evenly goes half as far as at the speed it has at first.
		distance := -speed[axis] * float32(duration.Seconds()) / 2
		isSeen := findAbsolute(distance) >= shortestCoast*placed.findUnitsPerPoint(axis)
		if isSeen && declared.scrollArea().canMove(axis, position[axis], distance) {
			state.scrolling.glides.start(scrollGlide[I]{
				id: id, axis: axis, destination: position[axis] + distance, timeLeft: duration, isPlayers: true, isCoast: true,
			})
		}
	}
}

// scroll has what scrolls by event, along each axis, from hit's topmost element upwards, do so.
func (state *Interface[I, W, M, D, T]) scroll(event InputEvent[W], hit pointerHit[I, W, M, D, T]) {
	delta := [2]float32{event.ScrollDelta.X, event.ScrollDelta.Y}
	for _, deltaAxis := range [2]axis{axisX, axisY} {
		declared, axis := state.findScrolled(hit.topmost, deltaAxis, delta[deltaAxis], event.InNotches)
		if declared == nil {
			continue
		}
		distance := delta[deltaAxis] * hit.placed.findUnitsPerPoint(axis)
		if event.InNotches {
			distance *= state.findScrollStep()
		}
		state.scrollBy(declared, axis, distance, event.InNotches)
	}
}

// scrollBy has the player scroll declared, a scroll area with an ID, along an axis by distance, in
// the units of its screen: at once or, with glides, gliding on from where it is headed.
func (state *Interface[I, W, M, D, T]) scrollBy(declared *declaredElement[I, M, D, T], axis axis, distance float32, glides bool) {
	id, _ := declared.id.Get()
	furthest := declared.scrollArea().furthest[axis]
	if !glides {
		state.scrolling.moveBy(id, axis, distance, furthest)
		return
	}
	destination := m.Clamp(state.scrolling.findScrollStart(id, axis, furthest)+distance, 0, furthest)
	state.scrollTo(id, axis, destination)
}

// scrollTo has the player scroll the area with id along an axis to destination, gliding there
// unless nothing glides.
func (state *Interface[I, W, M, D, T]) scrollTo(id I, axis axis, destination float32) {
	glideTime := state.findGlideTime()
	if glideTime == 0 {
		state.scrolling.moveTo(id, axis, destination)
		return
	}
	state.scrolling.glides.start(scrollGlide[I]{id: id, axis: axis, destination: destination, timeLeft: glideTime, isPlayers: true})
}

// scrollIntoView has the player scroll each area around declared, laid out, unless it is disabled,
// just far enough for declared to show.
func (state *Interface[I, W, M, D, T]) scrollIntoView(declared *declaredElement[I, M, D, T]) {
	declared.scrollAreasAround(func(area *declaredElement[I, M, D, T], start, length [2]float32) (movement [2]float32) {
		id, hasID := area.id.Get()
		if !hasID || area.isDisabled() {
			return movement
		}
		position := state.scrolling.positions[id]
		for _, axis := range [2]axis{axisX, axisY} {
			earlier := state.scrolling.glides.findDestination(id, axis, position[axis], area.scrollArea().furthest[axis])
			destination := area.findDestinationToShow(axis, earlier, start[axis], length[axis])
			movement[axis] = area.findMovement(axis, destination)
			if destination != earlier {
				state.scrollTo(id, axis, destination)
			}
		}
		return movement
	})
}

// scrollToFocus has the player scroll each area around what has focus, if it shows, as scrollIntoView
// does.
func (state *Interface[I, W, M, D, T]) scrollToFocus(trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W]) {
	if _, declared := trees.findShownFocus(focus); declared != nil {
		state.scrollIntoView(declared)
	}
}

// scrollAroundFocus scrolls what is around the focus of event's window, if something has it, at
// once, as event says.
func (state *Interface[I, W, M, D, T]) scrollAroundFocus(trees PlacedTrees[I, W, M, D, T], event InputEvent[W]) {
	focus := state.findFocused(event.Window)
	if focus == nil {
		return
	}
	state.showLook(focus)
	placed, declared := trees.findShownFocus(focus)
	delta := [2]float32{event.ScrollDelta.X, event.ScrollDelta.Y}
	for _, axis := range [2]axis{axisX, axisY} {
		if delta[axis] == 0 {
			continue
		}
		if area := declared.findMovableArea(axis); area != nil {
			state.scrollBy(area, axis, delta[axis]*placed.findUnitsPerPoint(axis), false)
		}
	}
}

// scrollByPage scrolls what is around focus by as much of it as shows.
func (state *Interface[I, W, M, D, T]) scrollByPage(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], isBackwards bool,
) {
	_, declared := trees.findShownFocus(focus)
	for _, axis := range [2]axis{axisY, axisX} {
		area := declared.findMovableArea(axis)
		if area == nil {
			continue
		}
		_, distance := area.contentRange(axis)
		if isBackwards {
			distance = -distance
		}
		state.scrollBy(area, axis, distance/area.tree.scale.pixelsPerUnit, true)
		return
	}
}

// scrollFocused scrolls declared, of placed, which has focus and is not disabled, a step along an
// axis where it is a scroll area with somewhere to go that way, and navigation could move focus
// onto nothing inside it. It answers whether it did.
func (state *Interface[I, W, M, D, T]) scrollFocused(
	placed *PlacedTree[I, W, M, D, T], declared *declaredElement[I, M, D, T], axis axis, isBackwards bool,
) bool {
	step := state.findScrollStep()
	if isBackwards {
		step = -step
	}
	if !declared.isScrollArea() || !state.canScroll(declared, axis, step) || placed.findFirstInside(declared, nil) != nil {
		return false
	}
	state.scrollBy(declared, axis, step*placed.findUnitsPerPoint(axis), true)
	return true
}

// findScrolled answers the element that a scroll along an axis, in the direction of delta's
// sign, scrolls, and the axis along which it does, from topmost, which may be nil, upwards. It
// answers nil where none does.
func (state *Interface[I, W, M, D, T]) findScrolled(
	topmost *declaredElement[I, M, D, T], wanted axis, delta float32, inNotches bool,
) (*declaredElement[I, M, D, T], axis) {
	var sideways *declaredElement[I, M, D, T]
	for declared := topmost.findAreaAround(); declared != nil; declared = declared.parent.findAreaAround() {
		if declared.isDisabled() {
			continue
		}
		switch {
		case state.canScroll(declared, wanted, delta):
			return declared, wanted
		case !inNotches:
		case declared.scrollArea().furthest[axisY] > 0:
			// It keeps a notch from turning sideways.
			sideways = nil
			inNotches = false
		case sideways == nil && state.canScroll(declared, axisX, delta):
			sideways = declared
		}
	}
	return sideways, axisX
}

// canScroll is whether declared, a scroll area with an ID, has somewhere to go along an axis in
// the direction of delta's sign, from where it is headed.
func (state *Interface[I, W, M, D, T]) canScroll(declared *declaredElement[I, M, D, T], axis axis, delta float32) bool {
	area := declared.scrollArea()
	id, _ := declared.id.Get()
	return area.canMove(axis, state.scrolling.findScrollStart(id, axis, area.furthest[axis]), delta)
}

// stopCoasts ends the coasts of the areas from topmost, which may be nil, upwards, and answers
// whether there were any.
func (state *Interface[I, W, M, D, T]) stopCoasts(topmost *declaredElement[I, M, D, T]) bool {
	isAnyStopped := false
	for area := topmost.findAreaAround(); area != nil; area = area.parent.findAreaAround() {
		id, _ := area.id.Get()
		if state.scrolling.glides.stopCoasts(id, axisFlagX|axisFlagY) {
			isAnyStopped = true
		}
	}
	return isAnyStopped
}

// stepGlides has the scroll areas that glide and coast do so for timePassed, but for those the
// player set off that are disabled in trees, and the one whose content or thumb is dragged, which
// stop.
func (state *Interface[I, W, M, D, T]) stepGlides(trees PlacedTrees[I, W, M, D, T], timePassed time.Duration) {
	state.scrolling.glides = slices.DeleteFunc(state.scrolling.glides, func(glide scrollGlide[I]) bool {
		return glide.isPlayers && trees.isScrollAreaDisabled(glide.id) || state.contentDrag.draggedID == m.Some(glide.id) ||
			state.isThumbHeld(glide.id, glide.axis)
	})
	state.scrolling.step(timePassed)
}

// findScrollStep answers how far a notch scrolls, in the window's points.
func (state *Interface[I, W, M, D, T]) findScrollStep() float32 {
	return cmp.Or(state.scrollStep, defaultScrollStep)
}

// findGlideTime answers how long a glide takes, zero where nothing glides.
func (state *Interface[I, W, M, D, T]) findGlideTime() time.Duration {
	if state.scrollsInstantly {
		return 0
	}
	return cmp.Or(state.scrollGlide, defaultScrollGlide)
}

// findCoastTime answers how long a coast takes, zero where nothing coasts.
func (state *Interface[I, W, M, D, T]) findCoastTime() time.Duration {
	if state.scrollsInstantly {
		return 0
	}
	return cmp.Or(state.scrollCoast, defaultScrollCoast)
}

// findCursorShape answers the shape the elements of trees give window's pointer, over
// topmost or over nothing, where they give it one.
func (state *Interface[I, W, M, D, T]) findCursorShape(
	window W, topmost *declaredElement[I, M, D, T], trees PlacedTrees[I, W, M, D, T],
) m.Maybe[CursorShape] {
	for index := range state.holds {
		if held := &state.holds[index]; held.window == window && !held.isByNavigation {
			if found, _ := trees.findElement(window, held.id, held.part); found != nil {
				return found.findCursorShape()
			}
			return held.cursor
		}
	}
	return topmost.findCursorShape()
}

// findDragThreshold answers the drag threshold in force.
func (state *Interface[I, W, M, D, T]) findDragThreshold() float32 {
	return cmp.Or(state.dragThreshold, defaultDragThreshold)
}

// findPointer answers window's pointer, which is valid until the next call, adding it
// where there is none yet.
func (state *Interface[I, W, M, D, T]) findPointer(window W) *pointer[I, W] {
	index := slices.IndexFunc(state.pointers, func(pointer pointer[I, W]) bool { return pointer.window == window })
	if index < 0 {
		index = len(state.pointers)
		state.pointers = append(state.pointers, pointer[I, W]{window: window})
	}
	return &state.pointers[index]
}

// closeWindow lets go of window's focus, of what is edited and of what is held in it,
// appending the interactions, and takes its pointer out of it for good.
func (state *Interface[I, W, M, D, T]) closeWindow(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	interactions = state.cancelHolds(func(held hold[I, W]) bool { return held.window == window }, interactions)
	interactions = state.tellEditEnd(window, interactions)
	if state.contentDrag.isHeldIn(window) {
		state.contentDrag.end()
	}
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		focus.focused = m.Maybe[followedElement[I]]{}
		interactions = state.tellFocus(trees, focus, interactions)
	}
	pointer := state.findPointer(window)
	pointer.isInside = false
	pointer.isClosed = true
	state.focuses = slices.DeleteFunc(state.focuses, func(focus windowFocus[I, W]) bool { return focus.window == window })
	state.navigationHolds = slices.DeleteFunc(state.navigationHolds, func(hold navigationHold[W]) bool { return hold.window == window })
	state.focusKeepers = slices.DeleteFunc(state.focusKeepers, func(keeper focusKeeper[I, W]) bool { return keeper.window == window })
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
	return focus.isLookShown || state.alwaysShowsFocus
}

// pressNavigation has the action event presses act, and be held, where something has focus
// in its window, or, for NavigationDismiss, where a text field of it is edited. NavigationPress
// and NavigationDismiss act once, and an action of a key used up or held off does nothing.
func (state *Interface[I, W, M, D, T]) pressNavigation(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], timePassed time.Duration, interactions []Interaction[I],
) []Interaction[I] {
	focus := state.findFocused(event.Window)
	if !state.pressesAction(event.Key, event.Action) {
		return interactions
	}
	if event.Action == NavigationDismiss && !event.IsRepeat && state.findEdit(event.Window) != nil {
		return state.cancelEditing(trees, event.Window, interactions)
	}
	if focus == nil {
		return interactions
	}
	switch event.Action {
	case NavigationPress, NavigationDismiss:
		if event.IsRepeat {
			return interactions
		}
		if event.Action == NavigationPress {
			return state.pressFocused(trees, focus, interactions)
		}
		return state.dismiss(trees, focus, interactions)
	}
	if !event.RepeatsItself {
		state.releaseNavigation(event.Window, event.Action)
		// The update's time, which the hold is then told of, passed before the press.
		timeLeft := cmp.Or(state.focusRepeatDelay, defaultFocusRepeatDelay) + timePassed
		state.navigationHolds = append(state.navigationHolds, navigationHold[W]{window: event.Window, action: event.Action, timeLeft: timeLeft})
	}
	return state.navigate(trees, focus, event.Action, interactions)
}

// pressFocused has what has focus, unless it is disabled, hold the left button, or only
// shows the focused look where that is hidden, and appends the interactions. A text field being
// edited is submitted in place of either.
func (state *Interface[I, W, M, D, T]) pressFocused(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], interactions []Interaction[I],
) []Interaction[I] {
	if !state.showLook(focus) {
		state.scrollToFocus(trees, focus)
		return interactions
	}
	if focusedID, _ := focus.findID(); state.isEdited(focus.window, focusedID) {
		if !state.isSubmittedByEnter(trees, focus.window, false) {
			return state.endEditing(trees, focus.window, interactions)
		}
		return state.submit(trees, focus.window, interactions)
	}
	// One pressed again was released unseen.
	interactions = state.cancelFocused(focus.window, interactions)
	earlierClick := state.lastClick
	state.lastClick = m.Maybe[hold[I, W]]{}
	placed, declared := trees.findShownFocus(focus)
	if declared == nil || declared.isDisabled() {
		return interactions
	}
	focused := makeFollowedElement(placed, declared)
	held := hold[I, W]{
		followedElement: focused,
		down:            focused.makeInteraction(InteractionDown, ButtonLeft, state.findPointer(focus.window).position),
		window:          focus.window,
		pressTime:       state.time,
		isByNavigation:  true,
	}
	return state.addHold(held, earlierClick, interactions)
}

// releaseFocused ends the hold of what had focus as it was pressed in window, if there is
// one, and appends the interactions: a click, where it has focus still, which starts the
// editing of a text field.
func (state *Interface[I, W, M, D, T]) releaseFocused(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	index := slices.IndexFunc(state.holds, func(hold hold[I, W]) bool { return hold.isByNavigation && hold.window == window })
	if index < 0 {
		return interactions
	}
	held := state.holds[index]
	state.holds = slices.Delete(state.holds, index, index+1)
	up := held.makeInteraction(InteractionUp, state.findPointer(window).position)
	if id, ok := state.Focused(window); !ok || id != held.down.ID {
		return append(interactions, up)
	}
	interactions = state.tellClick(held, up, interactions)
	return state.startEditing(trees, window, held.down.ID, interactions)
}

// cancelFocused ends the hold of what had focus as it was pressed in window, if there is one, as
// lost, and appends the interaction.
func (state *Interface[I, W, M, D, T]) cancelFocused(window W, interactions []Interaction[I]) []Interaction[I] {
	return state.cancelHolds(func(held hold[I, W]) bool { return held.isByNavigation && held.window == window }, interactions)
}

// dismiss appends the interaction of the innermost element that keeps focus inside it, unless
// that is disabled. Where there is none, it does nothing.
func (state *Interface[I, W, M, D, T]) dismiss(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], interactions []Interaction[I],
) []Interaction[I] {
	id, ok := findInnermostKeeper(state.focusKeepers, focus.window).Get()
	if !ok {
		return interactions
	}
	state.showLook(focus)
	placed, declared := trees.findKeeper(focus.window, id)
	if declared == nil || declared.isDisabled() {
		return interactions
	}
	keeper := makeFollowedElement(placed, declared)
	return append(interactions, keeper.makeInteraction(InteractionDismiss, ButtonNone, state.findPointer(focus.window).position))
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
			interval := cmp.Or(state.focusRepeatInterval, defaultFocusRepeatInterval)
			hold.timeLeft += interval
			if hold.timeLeft <= 0 {
				hold.timeLeft = interval
			}
			interactions = state.navigate(trees, state.findFocused(hold.window), hold.action, interactions)
		}
	}
	return interactions
}

// navigate has action move focus, which something has, or have what has it adjusted or scrolled,
// or only show the focused look where that is hidden, but for a page, which scrolls all the same.
func (state *Interface[I, W, M, D, T]) navigate(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], action NavigationAction, interactions []Interaction[I],
) []Interaction[I] {
	wasLookShown := state.showLook(focus)
	if action.isPage() {
		state.scrollByPage(trees, focus, action == NavigationPageUp)
		return interactions
	}
	if !wasLookShown {
		state.scrollToFocus(trees, focus)
		return interactions
	}
	if action.isDirection() {
		placed, declared := trees.findShownFocus(focus)
		if declared != nil && !declared.isDisabled() {
			axis, isBackwards := action.axis()
			if declared.isAdjustableAlong(axis) {
				adjusted := makeFollowedElement(placed, declared)
				adjust := adjusted.makeInteraction(InteractionAdjust, ButtonNone, state.findPointer(focus.window).position)
				adjust.Direction = action
				return append(interactions, adjust)
			}
			if state.scrollFocused(placed, declared, axis, isBackwards) {
				return interactions
			}
		}
	}
	focused, _ := focus.focused.Get()
	moved := trees.findNavigated(focus.window, focused, action, findInnermostKeeper(state.focusKeepers, focus.window))
	if !moved.Present() {
		return interactions
	}
	focus.focused = moved
	state.scrollToFocus(trees, focus)
	return state.tellFocus(trees, focus, interactions)
}

// showLook shows the focused look in the window of focus, where navigation is used, and
// answers whether what has focus showed already: by its look, or as the text field being edited.
func (state *Interface[I, W, M, D, T]) showLook(focus *windowFocus[I, W]) bool {
	id, _ := focus.findID()
	wasShown := state.showsLook(focus) || state.isEdited(focus.window, id)
	focus.isLookShown = true
	state.navigatedWindow = m.Some(focus.window)
	return wasShown
}

// hideFocusedLook hides the focused look in window, whose pointer is in use.
func (state *Interface[I, W, M, D, T]) hideFocusedLook(window W) {
	state.navigatedWindow = m.Maybe[W]{}
	if focus := findWindowFocus(state.focuses, window); focus != nil {
		focus.isLookShown = false
	}
}

// tellFocus appends the interactions of focus having moved since it was last told of, which
// ends the editing of a text field it has not moved onto.
func (state *Interface[I, W, M, D, T]) tellFocus(
	trees PlacedTrees[I, W, M, D, T], focus *windowFocus[I, W], interactions []Interaction[I],
) []Interaction[I] {
	focused, hasFocused := focus.focused.Get()
	told, hasTold := focus.told.Get()
	focus.told = focus.focused
	if hasFocused == hasTold && focused.id == told.id {
		return interactions
	}
	focus.isByClick = false
	focus.beforeClick = m.Maybe[followedElement[I]]{}
	if !hasFocused || !state.isEdited(focus.window, focused.id) {
		interactions = state.tellEditEnd(focus.window, interactions)
	}
	position := state.findPointer(focus.window).position
	if hasTold {
		if placed, declared := trees.findFocused(focus.window, told.id); placed != nil {
			told = makeFollowedElement(placed, declared)
		}
		interactions = append(interactions, told.makeInteraction(InteractionFocusOut, ButtonNone, position))
	}
	if hasFocused {
		interactions = append(interactions, focused.makeInteraction(InteractionFocusIn, ButtonNone, position))
	}
	return interactions
}

// findEdit answers the editing of window's text field, which is valid until the next
// ApplyInput, nil where none is edited.
func (state *Interface[I, W, M, D, T]) findEdit(window W) *textFieldEdit[I, W] {
	index := slices.IndexFunc(state.edits, func(edit textFieldEdit[I, W]) bool { return edit.window == window })
	if index < 0 {
		return nil
	}
	return &state.edits[index]
}

// isEdited is whether the text field with id is edited in window.
func (state *Interface[I, W, M, D, T]) isEdited(window W, id I) bool {
	edit := state.findEdit(window)
	return edit != nil && edit.id == id
}

// startEditing starts the editing of the element with id in window, with the caret at the end
// of its text, where it is a text field that is not disabled, nor edited already, and appends the
// interaction. The keys held are used up.
func (state *Interface[I, W, M, D, T]) startEditing(
	trees PlacedTrees[I, W, M, D, T], window W, id I, interactions []Interaction[I],
) []Interaction[I] {
	_, declared := trees.findEnabledTextField(window, id)
	if declared == nil || state.isEdited(window, id) {
		return interactions
	}
	interactions = state.tellEditEnd(window, interactions)
	var edit textFieldEdit[I, W]
	if index := state.findEarlierEdit(window, id); index >= 0 {
		// The update's input may have changed the text.
		edit = state.earlierEdits[index]
		state.earlierEdits = slices.Delete(state.earlierEdits, index, index+1)
	} else {
		edit = makeTextFieldEdit(trees, window, id)
	}
	edit.isCaretAtEnd = false
	edit.selection = makeCaretSelection(len(edit.text))
	edit.drag = textDrag{}
	edit.showCaret(state.time)
	state.edits = append(state.edits, edit)
	for index := range state.heldKeys {
		state.heldKeys[index].isUsedUp = true
	}
	return append(interactions, edit.makeInteraction(InteractionEditStart, ButtonNone, state.findPointer(window).position))
}

// findEarlierEdit answers where among the earlier edits that of the text field with id in window is,
// -1 where it is not.
func (state *Interface[I, W, M, D, T]) findEarlierEdit(window W, id I) int {
	return slices.IndexFunc(state.earlierEdits, func(edit textFieldEdit[I, W]) bool {
		return edit.window == window && edit.id == id
	})
}

// meetTextFieldRequest does what request asks, of a tree seen in window, and appends the
// interactions.
func (state *Interface[I, W, M, D, T]) meetTextFieldRequest(
	trees PlacedTrees[I, W, M, D, T], window W, request textFieldRequest[I], measurer M, interactions []Interaction[I],
) []Interaction[I] {
	if request.kind == textFieldRequestStopEditing {
		if state.findEdit(window) != nil {
			interactions = state.endEditing(trees, window, interactions)
		}
		return interactions
	}
	placed, declared := trees.findTextFieldFrom(window, request.id)
	if declared == nil {
		return interactions
	}
	if request.kind == textFieldRequestStartEditing {
		return state.startEditing(trees, placed.Window, request.id, interactions)
	}
	edit := state.findEdit(placed.Window)
	if !state.isEdited(placed.Window, request.id) {
		index := state.findEarlierEdit(placed.Window, request.id)
		if index < 0 {
			index = len(state.earlierEdits)
			state.earlierEdits = append(state.earlierEdits, makeTextFieldEdit(trees, placed.Window, request.id))
		}
		edit = &state.earlierEdits[index]
	}
	if request.kind == textFieldRequestSetSelection {
		edit.selection = request.selection
		edit.drag = textDrag{}
		edit.isCaretAtEnd = false
		edit.showCaret(state.time)
		return interactions
	}
	if declared.isDisabled() {
		return interactions
	}
	return state.editText(trees, edit, request.action, request.text, measurer, interactions)
}

// tellEditEnd ends the editing of window's text field, if one is edited, and appends the
// interaction.
func (state *Interface[I, W, M, D, T]) tellEditEnd(window W, interactions []Interaction[I]) []Interaction[I] {
	edit := state.findEdit(window)
	if edit == nil {
		return interactions
	}
	interactions = append(interactions, edit.makeInteraction(InteractionEditEnd, ButtonNone, state.findPointer(window).position))
	state.earlierEdits = append(state.earlierEdits, *edit)
	state.edits = slices.DeleteFunc(state.edits, func(edit textFieldEdit[I, W]) bool { return edit.window == window })
	return interactions
}

// endEditing ends the editing of window's text field, which there is, and has focus go back to
// what had it before a click gave it to the field, where that is still there.
func (state *Interface[I, W, M, D, T]) endEditing(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	id := state.findEdit(window).id
	interactions = state.tellEditEnd(window, interactions)
	if focus := state.findFocused(window); focus != nil {
		focus.goBackFrom(trees, id)
		interactions = state.tellFocus(trees, focus, interactions)
	}
	return interactions
}

// cancelEditing ends the editing of window's text field, which there is, as the player cancels
// it, for which what navigates counts as used, and appends the interactions.
func (state *Interface[I, W, M, D, T]) cancelEditing(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	if focus := state.findFocused(window); focus != nil {
		state.showLook(focus)
	}
	return state.endEditing(trees, window, interactions)
}

// isSubmittedByEnter is whether EditingActionEnter, with Shift held or not, submits the text field
// edited in window, which there is, and does not break its line.
func (state *Interface[I, W, M, D, T]) isSubmittedByEnter(
	trees PlacedTrees[I, W, M, D, T], window W, isShiftHeld bool,
) bool {
	_, declared := trees.findTextField(window, state.findEdit(window).id)
	field := declared.textField
	return !field.text.isMultiline() || field.submitsOnEnter && !isShiftHeld
}

// submit ends the editing of window's text field, which there is, as one whose text is
// finished, and appends the interactions.
func (state *Interface[I, W, M, D, T]) submit(
	trees PlacedTrees[I, W, M, D, T], window W, interactions []Interaction[I],
) []Interaction[I] {
	interactions = append(interactions, state.findEdit(window).makeInteraction(InteractionSubmit, ButtonNone, state.findPointer(window).position))
	return state.endEditing(trees, window, interactions)
}

// pressKey notes that the key event presses is held, and has it do what it does in the text
// field edited in its window, if one is, and appends the interactions.
func (state *Interface[I, W, M, D, T]) pressKey(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], measurer M, interactions []Interaction[I],
) []Interaction[I] {
	if !event.IsRepeat {
		// One pressed again was released unseen.
		state.releaseKey(event.Key)
	}
	isEditing := state.findEdit(event.Window) != nil
	index := slices.IndexFunc(state.heldKeys, func(held heldKey) bool { return held.key == event.Key })
	if index < 0 {
		index = len(state.heldKeys)
		state.heldKeys = append(state.heldKeys, heldKey{key: event.Key, isOfTyping: isEditing, printsOrEdits: event.PrintsOrEdits})
	}
	held := &state.heldKeys[index]
	state.pressedKey = event.Key
	state.pressedKeyTypesNothing = event.EditingAction != EditingActionNone
	if !isEditing || held.isUsedUp {
		return interactions
	}
	switch action := event.EditingAction; {
	case action == EditingActionEnter:
		if !state.isSubmittedByEnter(trees, event.Window, event.IsShiftHeld) {
			return state.editText(trees, state.findEdit(event.Window), EditingActionNone, "\n", measurer, interactions)
		}
		if event.IsRepeat {
			// The press broke the line, Shift being held then.
			return interactions
		}
		held.isUsedUp = true
		return state.submit(trees, event.Window, interactions)
	case action == EditingActionCancel:
		if event.IsRepeat {
			return interactions
		}
		held.isUsedUp = true
		return state.cancelEditing(trees, event.Window, interactions)
	case action.isMove():
		state.moveCaret(trees, event, measurer)
	case action.isDeletion():
		return state.editText(trees, state.findEdit(event.Window), action, "", measurer, interactions)
	}
	return interactions
}

// releaseKey notes that key is not held.
func (state *Interface[I, W, M, D, T]) releaseKey(key int32) {
	state.heldKeys = slices.DeleteFunc(state.heldKeys, func(held heldKey) bool { return held.key == key })
	state.pressedKeyTypesNothing = false
}

// isUsedUp is whether key, zero for none, is held and used up.
func (state *Interface[I, W, M, D, T]) isUsedUp(key int32) bool {
	return key != 0 && slices.ContainsFunc(state.heldKeys, func(held heldKey) bool { return held.key == key && held.isUsedUp })
}

// pressesAction is whether key, zero for none, presses action: one held may be used up, or held off
// by typing.
func (state *Interface[I, W, M, D, T]) pressesAction(key int32, action NavigationAction) bool {
	return key == 0 || !slices.ContainsFunc(state.heldKeys, func(held heldKey) bool {
		isHeldOff := held.isOfTyping && (held.printsOrEdits || !action.ActsWhileTyping())
		return held.key == key && (held.isUsedUp || isHeldOff)
	})
}

// typeCharacter types event's character into the text field edited in its window, if one is,
// and appends the interaction.
func (state *Interface[I, W, M, D, T]) typeCharacter(
	trees PlacedTrees[I, W, M, D, T], event InputEvent[W], measurer M, interactions []Interaction[I],
) []Interaction[I] {
	edit := state.findEdit(event.Window)
	if !isTypable(event.Character) || edit == nil || state.pressedKeyTypesNothing || state.isUsedUp(state.pressedKey) {
		return interactions
	}
	return state.editText(trees, edit, EditingActionNone, string(event.Character), measurer, interactions)
}

// moveCaret moves the caret of the text field edited in event's window, which there is, or selects
// in its text, as event does.
func (state *Interface[I, W, M, D, T]) moveCaret(trees PlacedTrees[I, W, M, D, T], event InputEvent[W], measurer M) {
	edit := state.findEdit(event.Window)
	edited := state.makeEditedText(trees, edit, measurer)
	if event.EditingAction.isMoveByPage() && !edited.field.text.isMultiline() {
		return
	}
	edit.selection = edited.move(edited.findSelection(edit.selection), event.EditingAction, event.IsShiftHeld)
	edit.drag = textDrag{}
	edit.showCaret(state.time)
}

// editText changes the text of edit's field, which trees have, by a deletion, which action is, or
// with EditingActionNone by inserting inserted, and appends the interaction of the change, if it is
// one.
func (state *Interface[I, W, M, D, T]) editText(
	trees PlacedTrees[I, W, M, D, T], edit *textFieldEdit[I, W], action EditingAction, inserted string,
	measurer M, interactions []Interaction[I],
) []Interaction[I] {
	edited := state.makeEditedText(trees, edit, measurer)
	edit.showCaret(state.time)
	selection, isChanged := edited.change(edit.selection, action, inserted)
	if !isChanged {
		return interactions
	}
	edit.text = edited.text
	edit.selection = selection
	edit.drag = textDrag{}
	interaction := edit.makeInteraction(InteractionEdit, ButtonNone, state.findPointer(edit.window).position)
	interaction.Text = edit.text
	return append(interactions, interaction)
}

// selectByPress has the left button, pressed on hit's target, whose editing edit is, place the caret
// there or, the last of clickCount clicks, select there, or with extends extend what is selected up
// to there.
func (state *Interface[I, W, M, D, T]) selectByPress(
	trees PlacedTrees[I, W, M, D, T], edit *textFieldEdit[I, W], hit pointerHit[I, W, M, D, T], clickCount int, extends bool,
	measurer M,
) {
	edited := state.makeEditedText(trees, edit, measurer)
	reached := edited.findSelectionAt(hit.target.findTextPoint(hit.position, edit.scroll), clickCount)
	edit.drag = textDrag{pressed: reached, clickCount: clickCount}
	if extends {
		edit.drag.pressed = makeCaretSelection(edited.findCharacter(edit.selection.otherEnd))
	}
	edit.selection = edit.drag.pressed.extendTo(reached)
	edit.showCaret(state.time)
}

// selectByDrag has held, where it is the left button's and that of a text field being edited, select
// up to pointerPoint, of the window, where its pointer is timePassed later, once that was moved.
func (state *Interface[I, W, M, D, T]) selectByDrag(
	trees PlacedTrees[I, W, M, D, T], held *hold[I, W], pointerPoint m.Vec2, timePassed time.Duration, measurer M,
) {
	edit := state.findEdit(held.window)
	if edit == nil || !held.isOn(edit.id, PartNone) || edit.drag.clickCount == 0 || !held.isOfButton(ButtonLeft) {
		return
	}
	placed, declared := trees.findTextField(edit.window, edit.id)
	if pointerPoint == held.pressPoint && !edit.drag.hasMoved || !placed.TakesPointer {
		return
	}
	edit.drag.hasMoved = true
	edited := state.makeEditedText(trees, edit, measurer)
	point := declared.findTextPoint(placed.PointsToUnits.TransformPoint(pointerPoint), edit.scroll)
	shown := declared.findShownText(edit.scroll)
	scrollTime := cmp.Or(state.textDragScrollTime, defaultTextDragScrollTime)
	if declared.textField.text.isMultiline() {
		point.Y = edit.drag.reach(point.Y, shown.Y, shown.Height, timePassed, scrollTime)
	} else {
		point.X = edit.drag.reach(point.X, shown.X, shown.Width, timePassed, scrollTime)
	}
	reached := edited.findSelectionAt(point, edit.drag.clickCount)
	selection := edit.drag.pressed.cutTo(edited.text).extendTo(reached)
	if selection != edit.selection {
		edit.selection = selection
		edit.showCaret(state.time)
	}
}

// makeEditedText answers the text of edit's field, which trees have, as edit has it.
func (state *Interface[I, W, M, D, T]) makeEditedText(
	trees PlacedTrees[I, W, M, D, T], edit *textFieldEdit[I, W], measurer M,
) editedText[M, D, T] {
	_, declared := trees.findTextField(edit.window, edit.id)
	_, shownHeight := declared.contentRange(axisY)
	return editedText[M, D, T]{
		text:             edit.text,
		measurer:         measurer,
		field:            declared.textField,
		states:           declared.visualStates,
		size:             declared.findTextRoom(measurer),
		shownHeight:      declared.tree.scale.scaleLengthToUnits(shownHeight),
		jumpsToWordStart: state.jumpsToWordStart,
		movesToTextEnd:   state.movesToTextEnd,
	}
}

// pointer is the pointer of one window.
type pointer[I, W comparable] struct {
	window W
	// position is where it last was, in the window's points.
	position m.Vec2
	// isInside is whether it is in the window, isLocked whether the window locks it,
	// and isOverElement whether it was over an element as the last ApplyInput ended.
	isInside      bool
	isLocked      bool
	isOverElement bool
	// isClosed is whether the window has closed, after which the pointer is dropped.
	isClosed bool
	// hovered is the target it was over then, where there was one that was not disabled.
	hovered m.Maybe[followedElement[I]]
}

// findHit answers what the pointer is over in trees: nothing outside its window, or in one
// that locks it.
func (pointer *pointer[I, W]) findHit[M, D, T any](trees PlacedTrees[I, W, M, D, T]) pointerHit[I, W, M, D, T] {
	return pointer.findHitAt(trees, pointer.position)
}

// findHitAt answers what findHit would with the pointer at point.
func (pointer *pointer[I, W]) findHitAt[M, D, T any](
	trees PlacedTrees[I, W, M, D, T], point m.Vec2,
) pointerHit[I, W, M, D, T] {
	if !pointer.isInside || pointer.isLocked {
		return pointerHit[I, W, M, D, T]{}
	}
	return trees.findHit(pointer.window, point)
}

// hover takes hit, in trees, whose target is given, as what the pointer is over, and appends
// the interactions of the target it was over and of the one it is.
func (pointer *pointer[I, W]) hover[M, D, T any](
	hit *pointerHit[I, W, M, D, T], target Target[I], trees PlacedTrees[I, W, M, D, T], interactions []Interaction[I],
) []Interaction[I] {
	earlier, wasOver := pointer.hovered.Get()
	id, isOver := target.findEnabledID()
	stays := wasOver && isOver && earlier.isOn(id, target.Part)
	if wasOver && !stays {
		earlier.follow(trees, pointer.window)
		interactions = append(interactions, earlier.makeInteraction(InteractionOut, ButtonNone, pointer.position))
	}
	if !isOver {
		pointer.hovered = m.Maybe[followedElement[I]]{}
		return interactions
	}
	hovered := makeFollowedElement(hit.placed, hit.target)
	pointer.hovered = m.Some(hovered)
	if !stays {
		interactions = append(interactions, hovered.makeInteraction(InteractionIn, ButtonNone, pointer.position))
	}
	return append(interactions, hovered.makeInteraction(InteractionHover, ButtonNone, pointer.position))
}

// heldKey is a key of the keyboard that is held.
type heldKey struct {
	key int32
	// isUsedUp is whether it types nothing and presses no action until it is released.
	isUsedUp bool
	// isOfTyping is whether it was pressed while a field was edited, and printsOrEdits whether it
	// does in one.
	isOfTyping    bool
	printsOrEdits bool
}

// navigationHold is a navigation action held.
type navigationHold[W comparable] struct {
	window W
	action NavigationAction
	// timeLeft is how long until it acts again.
	timeLeft time.Duration
}
