package input

import (
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// changeProcessor is the private resource of ProcessInput's own state, write
// locked by its runs alone, which so never overlap.
type changeProcessor struct {
	keyboardMouse kernel.ExclusiveSocket[KeyboardMouseSocket]
	// changes is the batch of one run as the socket reports it, events what
	// the run publishes, folded from it, and windows every window platform's
	// window state knows; their capacity is kept between runs.
	changes []Change
	events  []Change
	windows []platform.Window
	// focused is the window that had the focus at the last run, zero for
	// none.
	focused platform.Window
	// modifiers is what the last key change reported, whose lock states the
	// releases on focus loss carry.
	modifiers Modifiers
	// labelled is whether the state's labels were filled, on the first run
	// with a KeyboardMouseSocket.
	labelled bool
}

// followWindows brings state in step with platform's window state in manager,
// ahead of the run's changes: it releases every held key when the window that
// had the focus is gone, forgets the pointer of each window gone and tracks
// that of each new one, puts a pointer where the pump moved its cursor since
// the last run, takes out of hiddenPointers each window gone, and hides and
// shows each pointer as it says, adding its leave or enter to the run's events
// when the mouse is inside.
func (processor *changeProcessor) followWindows(state *State, manager *platform.WindowManager, hiddenPointers *HiddenPointers) {
	processor.windows = manager.AppendWindows(processor.windows[:0])
	if processor.focused != (platform.Window{}) && !slices.Contains(processor.windows, processor.focused) {
		processor.releaseKeys(state, processor.focused)
	}
	processor.focused = platform.Window{}
	hiddenPointers.forgetGone(manager, processor.windows)
	state.pointers = slices.DeleteFunc(state.pointers, func(pointer windowPointer) bool {
		return !slices.Contains(processor.windows, pointer.window)
	})
	for _, window := range processor.windows {
		if manager.IsFocused(window) {
			processor.focused = window
		}
		index := state.findPointer(window)
		if index < 0 {
			index = len(state.pointers)
			state.pointers = append(state.pointers, windowPointer{window: window})
		}
		pointer := &state.pointers[index]
		if position, moveCount := manager.AppliedCursorPosition(window); moveCount != pointer.cursorMoveCount {
			pointer.move(position)
			pointer.cursorMoveCount = moveCount
		}
		hidden := hiddenPointers.IsHidden(window)
		if pointer.inside && hidden != pointer.hidden {
			kind := ChangePointerEnter
			if hidden {
				kind = ChangePointerLeave
			}
			processor.events = append(processor.events, Change{Kind: kind, Window: window})
		}
		pointer.hidden = hidden
	}
}

// fold applies one change to state, and adds the events it makes to the
// run's: the change itself, but for the release of a key not held, a hidden
// pointer's moves, enters and leaves and a change naming a window state does
// not know, which make none, a pointer move, which replaces the window's
// earlier move of the run, its motion added, and a focus change, which makes
// none of its own, its loss releasing every held key whichever window it
// names. A key change carries its label as of its place in the run, and is a
// repeat when it presses a keyboard key already held, and a layout change
// rebuilds the labels. A pointer move in a locked window keeps the position and
// moves by its PointerDelta.
func (processor *changeProcessor) fold(state *State, manager *platform.WindowManager, change Change) {
	switch change.Kind {
	case ChangeFocus:
		if !change.Focused {
			processor.releaseKeys(state, change.Window)
		}
		return
	case ChangeLayout:
		state.rebuildLabels(processor.keyboardMouse.Get())
		processor.events = append(processor.events, change)
		return
	}
	pointerIndex := state.findPointer(change.Window)
	if pointerIndex < 0 {
		return
	}
	pointer := &state.pointers[pointerIndex]
	switch change.Kind {
	case ChangeKey:
		processor.modifiers = change.Modifiers
		change.label = state.Label(change.Key)
		if change.Pressed {
			change.repeat = change.Key.isKeyboardKey() && state.IsHeld(change.Key)
			state.press(change.Key)
		} else if state.IsHeld(change.Key) {
			state.release(change.Key)
		} else {
			return
		}
	case ChangePointerMove:
		if manager.EffectiveCursorMode(change.Window) == platform.CursorModeLocked {
			change.Position = pointer.position
		} else {
			change.PointerDelta = pointer.move(change.Position)
		}
		processor.coalesceMove(&change)
	case ChangePointerEnter:
		pointer.move(change.Position)
		pointer.inside = true
	case ChangePointerLeave:
		pointer.inside = false
	}
	switch change.Kind {
	case ChangePointerMove, ChangePointerEnter, ChangePointerLeave:
		if pointer.hidden {
			return
		}
	}
	processor.events = append(processor.events, change)
}

// coalesceMove takes the earlier move of move's window out of the run's
// events, if it has one, and adds its motion to move's.
func (processor *changeProcessor) coalesceMove(move *Change) {
	index := slices.IndexFunc(processor.events, func(event Change) bool {
		return event.Kind == ChangePointerMove && event.Window == move.Window
	})
	if index < 0 {
		return
	}
	earlier := processor.events[index]
	move.PointerDelta.X += earlier.PointerDelta.X
	move.PointerDelta.Y += earlier.PointerDelta.Y
	processor.events = slices.Delete(processor.events, index, index+1)
}

// releaseKeys releases every held key of state, and adds the releases to the
// run's events, in Key order, naming window, with the lock states alone for
// modifiers, and a mouse button's at window's pointer.
func (processor *changeProcessor) releaseKeys(state *State, window platform.Window) {
	processor.modifiers &= ModifierCapsLock | ModifierNumLock
	for key := range keyCount {
		if !state.IsHeld(key) {
			continue
		}
		state.release(key)
		release := Change{Kind: ChangeKey, Window: window, Key: key, Modifiers: processor.modifiers, label: state.Label(key)}
		if index := state.findPointer(window); index >= 0 && key.IsMouseButton() {
			release.Position = state.pointers[index].position
		}
		processor.events = append(processor.events, release)
	}
}
