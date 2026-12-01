package input

import (
	"cmp"
	"slices"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// changeProcessor is the private resource of ProcessInput's own state, write
// locked by its runs alone, which so never overlap.
type changeProcessor struct {
	keyboardMouse kernel.ExclusiveSocket[KeyboardMouseSocket]
	gamepads      kernel.ExclusiveSocket[GamepadSocket]
	// changes is the batch of one run as the sockets report it, events what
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
	// connectionCount is how many gamepads have connected, the last of them
	// given it as its handle.
	connectionCount uint64
	// keyboardPresses is what each key presses on the keyboard gamepad, what it
	// was mapped to as it went down, and the zero one for nothing.
	keyboardPresses [keyCount]keyboardGamepadTarget
}

// followWindows brings state in step with platform's window state in manager,
// ahead of the run's changes: it releases every held key when the window that
// had the focus is gone, forgets the pointer of each window gone and tracks
// that of each new one, puts a pointer where the pump moved its cursor since
// the last run, takes out of hiddenPointers and editedTextFields each window
// gone, and hides and shows each pointer as hiddenPointers says, adding its leave
// or enter to the run's events when the mouse is inside. Then, when there are
// windows and none has the focus, it releases the buttons of every gamepad but
// the keyboard's and puts their axes at rest, and at last it follows
// keyboardGamepad.
func (processor *changeProcessor) followWindows(state *State, manager *platform.WindowManager, hiddenPointers *HiddenPointers, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields) {
	processor.windows = manager.AppendWindows(processor.windows[:0])
	if processor.focused != (platform.Window{}) && !slices.Contains(processor.windows, processor.focused) {
		processor.releaseKeys(state, processor.focused)
	}
	focusedBefore := processor.focused
	processor.focused = platform.Window{}
	hiddenPointers.forgetGone(manager, processor.windows)
	editedTextFields.forgetGone(manager, processor.windows)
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
	state.gamepadsAtRest = len(processor.windows) > 0 && processor.focused == platform.Window{}
	if state.gamepadsAtRest {
		for index := range state.gamepads {
			if gamepad := &state.gamepads[index]; !gamepad.isKeyboard() {
				processor.releaseButtons(gamepad, focusedBefore)
			}
		}
	}
	processor.followKeyboardGamepad(state, keyboardGamepad, editedTextFields, cmp.Or(processor.focused, focusedBefore))
}

// isGone answers whether manager's window state, whose windows are known, does not
// know window, and its window request does not hold it: it has closed.
func isGone(window platform.Window, manager *platform.WindowManager, known []platform.Window) bool {
	_, requested := manager.Entry(window)
	return !requested && !slices.Contains(known, window)
}

// fold applies one change to state, and adds the events it makes to the
// run's: the change itself, but for a hidden pointer's moves, enters and leaves
// and a change naming a window state does not know, which make none, a pointer
// move, which replaces the window's earlier move of the run, its motion added,
// and a focus change, which makes none of its own, its loss releasing every held
// key whichever window it names. A layout change rebuilds the labels. A pointer
// move in a locked window keeps the position and moves by its PointerDelta. A key
// change is foldKey's, and a gamepad's foldGamepad's.
func (processor *changeProcessor) fold(state *State, manager *platform.WindowManager, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields, change Change) {
	if change.Kind >= ChangeGamepadConnected {
		processor.foldGamepad(state, change)
		return
	}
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
		processor.foldKey(state, keyboardGamepad, editedTextFields, change)
		return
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

// foldKey applies one key change to state, and adds its event to the run's, then
// those of what it presses or releases on the keyboard gamepad. The release of a
// key not held makes none. A key change carries its label as of its place in the
// run, and is a repeat when it presses a keyboard key already held. A press of a
// key already held presses nothing on the keyboard gamepad, and nor does one that
// typing in its window holds off.
func (processor *changeProcessor) foldKey(state *State, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields, change Change) {
	processor.modifiers = change.Modifiers
	held := state.keyboardMouse.held.has(change.Key)
	if !change.Pressed && !held {
		return
	}
	change.label = state.Label(change.Key)
	change.repeat = change.Pressed && held && change.Key.isKeyboardKey()
	if change.Pressed {
		state.keyboardMouse.press(change.Key)
	} else {
		state.keyboardMouse.release(change.Key)
	}
	processor.events = append(processor.events, change)
	window := change.Window
	if change.Key.IsMouseButton() {
		window = processor.focused
	}
	switch {
	case !change.Pressed:
		processor.releaseMapped(state, window, change.Key, false)
	case !held:
		processor.pressMapped(state, window, change.Key, keyboardGamepad.targetIn(change.Window, change.Key, editedTextFields))
	}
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

// releaseKeys releases every held key of the keyboard and mouse, and adds the
// releases, made up, to the run's events, in Key order, naming window, with the
// lock states alone for modifiers, and a mouse button's at window's pointer, each
// followed by those of what the key pressed on the keyboard gamepad.
func (processor *changeProcessor) releaseKeys(state *State, window platform.Window) {
	processor.modifiers &= ModifierCapsLock | ModifierNumLock
	for key := range keyCount {
		if !state.keyboardMouse.held.has(key) {
			continue
		}
		state.keyboardMouse.release(key)
		release := Change{Kind: ChangeKey, Window: window, Key: key, Modifiers: processor.modifiers, label: state.Label(key), madeUp: true}
		if index := state.findPointer(window); index >= 0 && key.IsMouseButton() {
			release.Position = state.pointers[index].position
		}
		processor.events = append(processor.events, release)
		processor.releaseMapped(state, window, key, true)
	}
}

// followKeyboardGamepad brings the keyboard gamepad in step with keyboardGamepad
// and editedTextFields, ahead of the run's changes: it makes up, naming window,
// the releases of what a key no longer mapped to it presses, and of what a key that
// typing in the focused window holds off does, and connects it when keyboardGamepad
// maps something and disconnects it when it maps nothing.
func (processor *changeProcessor) followKeyboardGamepad(state *State, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields, window platform.Window) {
	for key := range keyCount {
		pressed := processor.keyboardPresses[key]
		if pressed != (keyboardGamepadTarget{}) && pressed != keyboardGamepad.targetIn(processor.focused, key, editedTextFields) {
			processor.releaseMapped(state, window, key, true)
		}
	}
	gamepad := state.findKeyboardGamepad()
	empty := keyboardGamepad.targets == [keyCount]keyboardGamepadTarget{}
	switch {
	case gamepad == nil && !empty:
		processor.connect(state, 0, GamepadTypeKeyboard, "Keyboard")
	case gamepad != nil && empty:
		processor.disconnect(gamepad)
	}
}

// pressMapped has key, which presses nothing on the keyboard gamepad, press target
// there, unless that is nothing too, and adds the events this makes to the run's,
// naming window.
func (processor *changeProcessor) pressMapped(state *State, window platform.Window, key Key, target keyboardGamepadTarget) {
	if target != (keyboardGamepadTarget{}) {
		processor.keyboardPresses[key] = target
		processor.applyPresses(state.findKeyboardGamepad(), window, target, false)
	}
}

// releaseMapped releases what key presses on the keyboard gamepad, if anything,
// and adds the events this makes, the releases among them made up or not, to the
// run's, naming window.
func (processor *changeProcessor) releaseMapped(state *State, window platform.Window, key Key, madeUp bool) {
	if target := processor.keyboardPresses[key]; target != (keyboardGamepadTarget{}) {
		processor.keyboardPresses[key] = keyboardGamepadTarget{}
		processor.applyPresses(state.findKeyboardGamepad(), window, target, madeUp)
	}
}

// applyPresses brings target, on gamepad, the keyboard gamepad, in step with the
// keys that press it: a button is held while any does, its release made up or not,
// and an axis is moved each way that any presses it.
func (processor *changeProcessor) applyPresses(gamepad *gamepadState, window platform.Window, target keyboardGamepadTarget, madeUp bool) {
	if target.button != KeyUnknown {
		if pressed := slices.Contains(processor.keyboardPresses[:], target); pressed != gamepad.buttons.held.has(target.button) {
			processor.changeButton(gamepad, window, target.button, pressed, madeUp)
		}
	}
	moved, _, ok := target.axis()
	if !ok {
		return
	}
	var lowest, highest float32
	for _, press := range processor.keyboardPresses[:] {
		if axis, value, ok := press.axis(); ok && axis == moved {
			lowest = min(lowest, value)
			highest = max(highest, value)
		}
	}
	gamepad.axes[moved] = lowest + highest
}

// foldGamepad applies one gamepad change to state, and adds the events it makes
// to the run's: a connection its own, after the disconnection of the gamepad
// before it in the slot, a disconnection its own after the releases of the
// buttons held, a button its key change, naming the focused window, and an axis
// none. A change naming a slot with no gamepad, but for a connection, a press of
// a button held or while the gamepads are at rest, and a release of one not held
// do nothing.
func (processor *changeProcessor) foldGamepad(state *State, change Change) {
	gamepad := state.findGamepadInSlot(change.Slot)
	if change.Kind == ChangeGamepadConnected {
		if gamepad != nil {
			processor.disconnect(gamepad)
		}
		processor.connect(state, change.Slot, change.GamepadType, processor.gamepads.Get().Name(change.Slot))
		return
	}
	if gamepad == nil {
		return
	}
	switch change.Kind {
	case ChangeGamepadDisconnected:
		processor.disconnect(gamepad)
	case ChangeGamepadButton:
		if change.Pressed != gamepad.buttons.held.has(change.Key) && !(change.Pressed && state.gamepadsAtRest) {
			processor.changeButton(gamepad, processor.focused, change.Key, change.Pressed, false)
		}
	case ChangeGamepadAxis:
		gamepad.axes[change.Axis] = change.AxisValue
	}
}

// connect connects a gamepad in slot, giving it a handle of its own, and adds
// the connection to the run's events.
func (processor *changeProcessor) connect(state *State, slot int, gamepadType GamepadType, name string) {
	processor.connectionCount++
	gamepad := Gamepad{id: processor.connectionCount}
	state.gamepads = append(state.gamepads, gamepadState{gamepad: gamepad, connected: true, slot: slot, name: name, gamepadType: gamepadType})
	processor.events = append(processor.events, Change{Kind: ChangeGamepadConnected, GamepadType: gamepadType, gamepad: gamepad})
}

// disconnect releases gamepad's buttons and disconnects it, leaving its handle
// and the run's edges alone, and adds the releases and then the disconnection to
// the run's events.
func (processor *changeProcessor) disconnect(gamepad *gamepadState) {
	processor.releaseButtons(gamepad, processor.focused)
	*gamepad = gamepadState{gamepad: gamepad.gamepad, buttons: gamepad.buttons}
	processor.events = append(processor.events, Change{Kind: ChangeGamepadDisconnected, gamepad: gamepad.gamepad})
}

// releaseButtons releases every held button of gamepad, and adds the releases,
// made up, to the run's events, in Key order but OK and cancel after the button
// that means them, naming window.
func (processor *changeProcessor) releaseButtons(gamepad *gamepadState, window platform.Window) {
	for key := KeyGamepadSouth; key.IsGamepadButton(); key++ {
		if gamepad.buttons.held.has(key) {
			processor.changeButton(gamepad, window, key, false, true)
		}
	}
}

// changeButton presses key on gamepad, or releases it when pressed is false, and
// adds its key change, made up or not, to the run's events, naming window, and then
// does the same with OK or cancel, when key means it on gamepad.
func (processor *changeProcessor) changeButton(gamepad *gamepadState, window platform.Window, key Key, pressed, madeUp bool) {
	if pressed {
		gamepad.buttons.press(key)
	} else {
		gamepad.buttons.release(key)
	}
	processor.events = append(processor.events, Change{Kind: ChangeKey, Window: window, Key: key, Pressed: pressed, madeUp: madeUp, gamepad: gamepad.gamepad})
	if meant := gamepad.gamepadType.keyMeantBy(key); meant != KeyUnknown {
		processor.changeButton(gamepad, window, meant, pressed, madeUp)
	}
}
