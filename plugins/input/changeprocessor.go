package input

import (
	"cmp"
	"slices"
	"time"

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
	// toldEdited holds the windows the KeyboardMouseSocket was last told a
	// text field is edited in, each with the area it was told, the zero one for
	// none; its capacity is kept between runs.
	toldEdited editedTextFields
}

// followWindows brings state in step with platform's window state in manager,
// ahead of the run's changes: it releases every held key but the agent's when
// the window that had the focus is gone, forgets the pointer of each window gone and tracks
// that of each new one, puts a pointer where the pump moved its cursor since
// the last run, takes out of hiddenPointers, fingerMice and editedTextFields each
// window gone, and hides and shows each pointer as hiddenPointers says and turns
// each finger mouse on and off as fingerMice does, adding the pointer's leave or
// enter to the run's events when the mouse is inside. A finger mouse turned on
// while KeyMouseLeft is held over its window has its finger down. Then, when there are
// windows and none has the focus, it releases the buttons of every gamepad but
// the keyboard's and the agent's and puts their axes at rest, and at last it
// follows keyboardGamepad.
func (processor *changeProcessor) followWindows(state *State, manager *platform.WindowManager, hiddenPointers *HiddenPointers, fingerMice *FingerMice, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields) {
	processor.windows = manager.AppendWindows(processor.windows[:0])
	if processor.focused != (platform.Window{}) && !slices.Contains(processor.windows, processor.focused) {
		processor.releaseKeys(state, processor.focused)
	}
	focusedBefore := processor.focused
	processor.focused = platform.Window{}
	hiddenPointers.forgetGone(manager, processor.windows)
	fingerMice.forgetGone(manager, processor.windows)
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
		wasInside := pointer.isInside()
		pointer.hidden = hiddenPointers.IsHidden(window)
		if fingerMouse := fingerMice.IsFingerMouse(window); fingerMouse != pointer.fingerMouse {
			pointer.fingerMouse = fingerMouse
			pointer.fingerDown = fingerMouse && pointer.inside && state.keyboardMouse.held.has(KeyMouseLeft)
			pointer.kind = PointerKindMouse
			if fingerMouse {
				pointer.kind = PointerKindTouch
			}
		}
		switch inside := pointer.isInside(); {
		case inside && !wasInside:
			processor.events = append(processor.events, Change{Kind: ChangePointerEnter, Window: window, PointerKind: pointer.kind})
		case !inside && wasInside:
			processor.events = append(processor.events, Change{Kind: ChangePointerLeave, Window: window})
		}
	}
	state.gamepadsAtRest = len(processor.windows) > 0 && processor.focused == platform.Window{}
	if state.gamepadsAtRest {
		for index := range state.gamepads {
			if gamepad := &state.gamepads[index]; gamepad.isFromSocket() {
				processor.releaseButtons(gamepad, focusedBefore)
			}
		}
	}
	processor.followKeyboardGamepad(state, keyboardGamepad, editedTextFields, cmp.Or(processor.focused, focusedBefore))
}

// tellEdited tells keyboardMouse what changed in editedTextFields since it last
// told it: each window edited no more, one that closed among them, then each
// window newly edited, with its area where one was set, and each area that
// changed.
func (processor *changeProcessor) tellEdited(keyboardMouse KeyboardMouseSocket, editedTextFields *editedTextFields) {
	for index := range processor.toldEdited.windows {
		if told := &processor.toldEdited.windows[index]; !editedTextFields.IsEdited(told.window) {
			keyboardMouse.SetEdited(told.window, false)
		}
	}
	for index := range editedTextFields.windows {
		edited := &editedTextFields.windows[index]
		toldArea := editedArea{}
		if told := processor.toldEdited.find(edited.window); told != nil {
			toldArea = told.area
		} else {
			keyboardMouse.SetEdited(edited.window, true)
		}
		if edited.area != toldArea {
			keyboardMouse.SetEditedArea(edited.window, edited.area.rect, edited.area.cursor)
		}
	}
	processor.toldEdited.windows = append(processor.toldEdited.windows[:0], editedTextFields.windows...)
}

// fold applies one change to state, and adds the events it makes to the
// run's: the change itself, but for the moves, enters and leaves of a pointer
// out of play and a change naming a window state does not know, which make
// none, a pointer
// move, which replaces the window's earlier move of the run, its motion added,
// and a focus change, which makes none of its own, its loss releasing every held
// key but the agent's whichever window it names. A layout change rebuilds the labels. A pointer
// move in a locked window keeps the position and moves by its PointerDelta. A key
// change is foldKey's, and a gamepad's foldGamepad's. A pointer change, and a
// mouse button's, drives the window's pointer, as touch in a finger mouse's
// window. A touch press of KeyMouseLeft puts the finger down first, and the
// release of KeyMouseLeft lifts it after. A touch's leave while its finger is
// down makes up that release first: the touch was cancelled.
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
		if change.Key.IsMouseButton() {
			pointer.drive(&change)
		}
		if change.Key == KeyMouseLeft && change.Pressed && change.PointerKind == PointerKindTouch && !pointer.fingerDown {
			processor.putFingerDown(pointer, change.Position)
		}
		processor.foldKey(state, keyboardGamepad, editedTextFields, change)
		if change.Key == KeyMouseLeft && !change.Pressed {
			processor.liftFinger(state)
		}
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
		if change.PointerKind == PointerKindTouch && pointer.fingerDown {
			processor.releaseMadeUp(state, change.Window, KeyMouseLeft)
		}
		pointer.inside = false
	}
	switch change.Kind {
	case ChangePointerMove, ChangePointerEnter, ChangePointerLeave:
		pointer.drive(&change)
		if pointer.hidden || pointer.kind == PointerKindTouch && !pointer.fingerDown {
			return
		}
	}
	processor.events = append(processor.events, change)
}

// putFingerDown puts the finger of pointer, which touch drove last, down at
// position, and adds the pointer's enter to the run's events when the mouse is
// over its window and it is not hidden.
func (processor *changeProcessor) putFingerDown(pointer *windowPointer, position platform.Point) {
	pointer.move(position)
	pointer.fingerDown = true
	if pointer.isInside() {
		processor.events = append(processor.events, Change{Kind: ChangePointerEnter, Window: pointer.window, PointerKind: pointer.kind})
	}
}

// liftFinger lifts the finger that is down, KeyMouseLeft having been
// released, and adds its pointer's leave to the run's events when the pointer
// was inside.
func (processor *changeProcessor) liftFinger(state *State) {
	for index := range state.pointers {
		pointer := &state.pointers[index]
		if !pointer.fingerDown {
			continue
		}
		wasInside := pointer.isInside()
		pointer.fingerDown = false
		if wasInside {
			processor.events = append(processor.events, Change{Kind: ChangePointerLeave, Window: pointer.window})
		}
	}
}

// foldKey applies one key change to state, and adds its event to the run's, then
// those of what it presses or releases on the keyboard gamepad. The release of a
// key not held makes none. A key change carries its label as of its place in the
// run, and is a repeat when it presses a keyboard key already held. A press of a
// key already held presses nothing on the keyboard gamepad, and nor does one that
// typing in its window holds off. A release, whoever's, ends the agent's hold of
// the key, and the agent's press begins it; the agent's change carries the
// modifiers of the keys held once it is folded.
func (processor *changeProcessor) foldKey(state *State, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields, change Change) {
	if !change.agent {
		processor.modifiers = change.Modifiers
	}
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
		state.agentKeys.remove(change.Key)
	}
	if change.agent {
		change.Modifiers = processor.findModifiers(state.keyboardMouse.held)
		processor.modifiers = change.Modifiers
		if change.Pressed {
			state.agentKeys.add(change.Key)
		}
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

// foldAgentCalls folds the steps of each call in queue that are due, in the
// order the calls came, each up to its next delay, from which the steps after it
// fall due once the delays in a row before them have passed. Then it answers
// each call whose steps are all folded and whose last delay has passed with the
// state as the run leaves it, and takes it out of queue, as it does each call
// that gave up, folding no more of it.
func (processor *changeProcessor) foldAgentCalls(queue *agentQueue, state *State, manager *platform.WindowManager, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields) {
	if len(queue.calls) == 0 {
		return
	}
	now := time.Now()
	for index := range queue.calls {
		call := &queue.calls[index]
		request, waiting := call.slot.Request()
		call.gaveUp = !waiting
		if call.gaveUp || now.Before(call.due) {
			continue
		}
		steps := request.Steps
		for ; call.nextStep < len(steps) && steps[call.nextStep].Kind != "delay"; call.nextStep++ {
			processor.foldStep(state, manager, keyboardGamepad, editedTextFields, steps[call.nextStep], call.windows[call.nextStep])
		}
		call.due = now
		for ; call.nextStep < len(steps) && steps[call.nextStep].Kind == "delay"; call.nextStep++ {
			call.due = call.due.Add(time.Duration(steps[call.nextStep].Milliseconds) * time.Millisecond)
		}
	}
	waitingCalls := queue.calls[:0]
	for _, call := range queue.calls {
		switch {
		case call.gaveUp:
		case call.nextStep < len(call.windows) || now.Before(call.due):
			waitingCalls = append(waitingCalls, call)
		default:
			call.slot.Answer(makeStateResponse(state, processor, manager), nil)
		}
	}
	clear(queue.calls[len(waitingCalls):])
	queue.calls = waitingCalls
}

// foldStep folds one of the agent's steps, but a delay, as the changes a source
// would report for it, acting in window, and adds the events they make to the
// run's. A key goes to the focused window, a mouse button to the one whose
// pointer is inside, at its position, either to window when there is none, and
// carries the modifiers of the keys held once it is folded; a key it presses is
// the agent's. A move or move_by puts window's pointer where it says, entering
// window first, after the leave of the window the pointer was inside, unless it
// is inside window already. A scroll is at window's pointer, with the modifiers
// of the keys held, and text is typed in the focused window, or window. A step
// in a window the state no longer knows does nothing, as a source's change in
// one does. A gamepad step presses, releases or moves the agent's gamepad as a
// source's change does a source's gamepad, connecting it first if no gamepad
// step has yet, but it heeds no focus rule.
func (processor *changeProcessor) foldStep(state *State, manager *platform.WindowManager, keyboardGamepad *keyboardGamepad, editedTextFields *editedTextFields, step SendStep, window platform.Window) {
	keyWindow := cmp.Or(processor.focused, window)
	switch step.Kind {
	case "key_down", "key_up":
		change := Change{Kind: ChangeKey, Window: keyWindow, Key: step.Key, Pressed: step.Kind == "key_down", agent: true}
		if step.Key.IsMouseButton() {
			change.Window = window
			if index := slices.IndexFunc(state.pointers, func(pointer windowPointer) bool { return pointer.inside }); index >= 0 {
				change.Window = state.pointers[index].window
			}
			change.Position = state.pointer(change.Window).position
		}
		processor.fold(state, manager, keyboardGamepad, editedTextFields, change)
	case "move", "move_by":
		index := state.findPointer(window)
		if index < 0 {
			return
		}
		pointer := state.pointers[index]
		position := platform.Point{X: step.X, Y: step.Y}
		if step.Kind == "move_by" {
			position = platform.Point{X: pointer.position.X + step.DeltaX, Y: pointer.position.Y + step.DeltaY}
		}
		if !pointer.inside {
			for _, other := range state.pointers {
				if other.inside {
					processor.fold(state, manager, keyboardGamepad, editedTextFields, Change{Kind: ChangePointerLeave, Window: other.window})
				}
			}
			processor.fold(state, manager, keyboardGamepad, editedTextFields, Change{Kind: ChangePointerEnter, Window: window, Position: position})
		}
		motion := platform.Point{X: position.X - pointer.position.X, Y: position.Y - pointer.position.Y}
		processor.fold(state, manager, keyboardGamepad, editedTextFields, Change{Kind: ChangePointerMove, Window: window, Position: position, PointerDelta: motion})
	case "scroll":
		processor.fold(state, manager, keyboardGamepad, editedTextFields, Change{
			Kind:        ChangeScroll,
			Window:      window,
			ScrollDelta: platform.Point{X: step.DeltaX, Y: step.DeltaY},
			ScrollLines: step.Lines,
			Position:    state.pointer(window).position,
			Modifiers:   processor.findModifiers(state.keyboardMouse.held),
		})
	case "text":
		for _, character := range step.Text {
			processor.fold(state, manager, keyboardGamepad, editedTextFields, Change{Kind: ChangeText, Window: keyWindow, Char: character})
		}
	case "gamepad_down", "gamepad_up":
		processor.foldGamepadInput(state, processor.findOrConnectAgentGamepad(state), Change{Kind: ChangeGamepadButton, Key: step.Button, Pressed: step.Kind == "gamepad_down"})
	case "gamepad_axis":
		processor.foldGamepadInput(state, processor.findOrConnectAgentGamepad(state), Change{Kind: ChangeGamepadAxis, Axis: step.Axis, AxisValue: step.Value})
	}
}

// findOrConnectAgentGamepad answers the agent's gamepad, first connecting it,
// named "Agent", of GamepadTypeUnknown, in no slot of the GamepadSocket's, if
// it is not connected yet. It never disconnects.
func (processor *changeProcessor) findOrConnectAgentGamepad(state *State) *gamepadState {
	gamepad := state.findConnected(func(candidate *gamepadState) bool { return candidate.agent })
	if gamepad == nil {
		gamepad = processor.connect(state, 0, GamepadTypeUnknown, "Agent")
		gamepad.agent = true
	}
	return gamepad
}

// findModifiers answers the modifiers in force while the keys of held are held:
// those of its modifier keys, and the lock states as the sources last reported
// them.
func (processor *changeProcessor) findModifiers(held keySet) Modifiers {
	modifiers := processor.modifiers & (ModifierCapsLock | ModifierNumLock)
	for key := KeyLeftShift; key <= KeyRightSuper; key++ {
		if held.has(key) {
			modifiers |= key.modifier()
		}
	}
	return modifiers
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

// releaseKeys releases every held key of the keyboard and mouse but those the
// agent pressed, as releaseMadeUp does, in Key order, naming window, with the
// lock states alone for modifiers.
func (processor *changeProcessor) releaseKeys(state *State, window platform.Window) {
	processor.modifiers &= ModifierCapsLock | ModifierNumLock
	for key := range keyCount {
		if !state.agentKeys.has(key) {
			processor.releaseMadeUp(state, window, key)
		}
	}
}

// releaseMadeUp releases key, whoever's, when it is held, and adds its
// release, made up, to the run's events, naming window, with the modifiers the
// sources last reported, and a mouse button's at window's pointer, of the kind
// that drove it last, followed by those of what the key pressed on the
// keyboard gamepad, and KeyMouseLeft's by what lifting a finger makes.
func (processor *changeProcessor) releaseMadeUp(state *State, window platform.Window, key Key) {
	if !state.keyboardMouse.held.has(key) {
		return
	}
	state.keyboardMouse.release(key)
	state.agentKeys.remove(key)
	release := Change{Kind: ChangeKey, Window: window, Key: key, Modifiers: processor.modifiers, label: state.Label(key), madeUp: true}
	if index := state.findPointer(window); index >= 0 && key.IsMouseButton() {
		release.Position = state.pointers[index].position
		release.PointerKind = state.pointers[index].kind
	}
	processor.events = append(processor.events, release)
	processor.releaseMapped(state, window, key, true)
	if key == KeyMouseLeft {
		processor.liftFinger(state)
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
// buttons held, and a button or an axis what foldGamepadInput makes. A change
// naming a slot with no gamepad, but for a connection, does nothing.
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
	default:
		processor.foldGamepadInput(state, gamepad, change)
	}
}

// foldGamepadInput applies a button or axis change to gamepad, a source's or
// the agent's, and adds the events it makes to the run's: a button its key
// change, naming the focused window, and an axis none. A press of a button held,
// a release of one not held, and a press of a source's while the gamepads are at
// rest do nothing.
func (processor *changeProcessor) foldGamepadInput(state *State, gamepad *gamepadState, change Change) {
	switch change.Kind {
	case ChangeGamepadButton:
		if change.Pressed != gamepad.buttons.held.has(change.Key) && !(change.Pressed && state.gamepadsAtRest && gamepad.isFromSocket()) {
			processor.changeButton(gamepad, processor.focused, change.Key, change.Pressed, false)
		}
	case ChangeGamepadAxis:
		gamepad.axes[change.Axis] = change.AxisValue
	}
}

// connect connects a gamepad in slot, giving it a handle of its own, adds the
// connection to the run's events, and answers the gamepad's state, valid until
// a gamepad connects.
func (processor *changeProcessor) connect(state *State, slot int, gamepadType GamepadType, name string) *gamepadState {
	processor.connectionCount++
	gamepad := Gamepad{id: processor.connectionCount}
	state.gamepads = append(state.gamepads, gamepadState{gamepad: gamepad, connected: true, slot: slot, name: name, gamepadType: gamepadType})
	processor.events = append(processor.events, Change{Kind: ChangeGamepadConnected, GamepadType: gamepadType, gamepad: gamepad})
	return &state.gamepads[len(state.gamepads)-1]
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
