package input

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// processInput is ProcessInput: it collects the keyboard and mouse changes
// through the bound KeyboardMouseSocket and then the gamepads' through the
// GamepadSocket, brings the state in step with platform's window state and the
// pointers the game hides, the keyboard gamepad it maps and the text fields being
// edited, folds the changes into it, then publishes the events in order. From a socket not bound it collects nothing.
func processInput(k *kernel.Kernel, _ kernel.NoArg, processorHandle kernel.Write[*changeProcessor], stateHandle kernel.Write[*State], managerHandle kernel.Read[*platform.WindowManager], hiddenPointersHandle kernel.Write[*HiddenPointers], keyboardGamepadHandle kernel.Read[KeyboardGamepad], editedTextFieldsHandle kernel.Write[EditedTextFields]) kernel.NoResult {
	processor := processorHandle.Get()
	state := stateHandle.Get()
	manager := managerHandle.Get()
	keyboardGamepad := keyboardGamepadHandle.Get().(*keyboardGamepad)
	editedTextFields := editedTextFieldsHandle.Get().(*editedTextFields)
	processor.changes = processor.changes[:0]
	processor.events = processor.events[:0]
	if keyboardMouse := processor.keyboardMouse.Get(); keyboardMouse != nil {
		processor.changes = keyboardMouse.AppendChanges(processor.changes)
		if !processor.labelled {
			state.rebuildLabels(keyboardMouse)
			processor.labelled = true
		}
	}
	keyboardMouseCount := len(processor.changes)
	if gamepads := processor.gamepads.Get(); gamepads != nil {
		processor.changes = gamepads.AppendChanges(processor.changes)
	}
	for index := range processor.changes {
		processor.changes[index].check(index >= keyboardMouseCount)
	}
	state.startRun()
	processor.followWindows(state, manager, hiddenPointersHandle.Get(), keyboardGamepad, editedTextFields)
	for _, change := range processor.changes {
		processor.fold(state, manager, keyboardGamepad, editedTextFields, change)
	}
	for _, event := range processor.events {
		switch event.Kind {
		case ChangeKey:
			k.Publish(KeyEvent{Window: event.Window, Gamepad: event.gamepad, Key: event.Key, Pressed: event.Pressed, MadeUp: event.madeUp, Repeat: event.repeat, Modifiers: event.Modifiers, Position: event.Position, Label: event.label})
		case ChangeText:
			k.Publish(TextEvent{Window: event.Window, Char: event.Char})
		case ChangePointerMove:
			k.Publish(PointerMoveEvent{Window: event.Window, Position: event.Position, Delta: event.PointerDelta})
		case ChangeScroll:
			k.Publish(ScrollEvent{Window: event.Window, Delta: event.ScrollDelta, Lines: event.ScrollLines, Position: event.Position, Modifiers: event.Modifiers})
		case ChangePointerEnter:
			k.Publish(PointerEnterEvent{Window: event.Window})
		case ChangePointerLeave:
			k.Publish(PointerLeaveEvent{Window: event.Window})
		case ChangeLayout:
			k.Publish(LayoutChangedEvent{})
		case ChangeGamepadConnected:
			k.Publish(GamepadConnectedEvent{Gamepad: event.gamepad, Type: event.GamepadType})
		case ChangeGamepadDisconnected:
			k.Publish(GamepadDisconnectedEvent{Gamepad: event.gamepad})
		}
	}
	return kernel.NoResult{}
}

// makeAnswerState is input_state's constructor: it reads the State, the lock
// states the change processor last saw reported, and the window manager's
// titles, and its body answers what they hold, changing nothing.
func makeAnswerState(access *kernel.Access) func(k *kernel.Kernel, request StateRequest) (StateResponse, error) {
	stateHandle := access.Read[*State]()
	processorHandle := access.Read[*changeProcessor]()
	managerHandle := access.Read[*platform.WindowManager]()
	return func(*kernel.Kernel, StateRequest) (StateResponse, error) {
		return makeStateResponse(stateHandle.Get(), processorHandle.Get(), managerHandle.Get()), nil
	}
}
