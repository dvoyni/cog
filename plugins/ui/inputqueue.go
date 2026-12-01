package ui

import (
	"runtime"
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// inputEvent is libs/ui's event, in one of platform's windows.
type inputEvent = engine.InputEvent[platform.Window]

// inputQueue is ui's private state of what happened since the last update, as input's
// and platform's events told it, in the order they came.
type inputQueue struct {
	events []collectedEvent
	// navigation makes navigation actions of the keys among them, and of the sticks.
	navigation navigationInput
	// taken, lockedWindows and windows are takeInput's, kept for their capacity.
	taken         []inputEvent
	lockedWindows []platform.Window
	windows       []platform.Window
}

// takeInput answers what happened in timePassed, which is valid until the queue's lock is let
// go of, and empties the queue, keys saying which keys navigate. Last in it, but for what is
// held to navigate, is where the pointer is now, as state has it, in each window open in manager:
// movement is handled once an update, and neither a cursor the game moves nor a pointer that
// enters a window tells of a move.
func (q *inputQueue) takeInput(state *input.State, manager *platform.WindowManager, keys *focusKeys, timePassed time.Duration) engine.Input[platform.Window] {
	q.taken = q.taken[:0]
	// lastKey is the key of the keyboard told of last, KeyUnknown where a mouse button was pressed
	// since. What a key or a button presses on the keyboard gamepad comes right behind it.
	lastKey := input.KeyUnknown
	for _, event := range q.events {
		if event.key.Key != input.KeyUnknown {
			keyboardKey := event.key.Key
			switch {
			case !keyboardKey.IsGamepadButton():
				lastKey = keyboardKey
			case state.GamepadType(event.key.Gamepad) == input.GamepadTypeKeyboard:
				keyboardKey = lastKey
			default:
				keyboardKey = input.KeyUnknown
			}
			q.taken = appendKey(q.taken, event.key)
			q.taken = q.navigation.appendKey(q.taken, event.key, keyboardKey, keys)
			continue
		}
		if event.Kind == engine.InputEventPress {
			lastKey = input.KeyUnknown
		}
		q.taken = append(q.taken, event.inputEvent)
	}
	q.events = q.events[:0]
	var focused platform.Window
	q.lockedWindows = q.lockedWindows[:0]
	q.windows = manager.AppendWindows(q.windows[:0])
	for _, window := range q.windows {
		if !manager.IsOpen(window) {
			continue
		}
		q.taken = append(q.taken, inputEvent{
			Kind:     engine.InputEventPointerMove,
			Window:   window,
			Position: m.Vec2(state.PointerPosition(window)),
		})
		if manager.IsFocused(window) {
			focused = window
		}
		if manager.EffectiveCursorMode(window) == platform.CursorModeLocked {
			q.lockedWindows = append(q.lockedWindows, window)
		}
	}
	q.taken = q.navigation.appendLevels(q.taken, state, keys, focused, timePassed)
	return engine.Input[platform.Window]{Events: q.taken, LockedWindows: q.lockedWindows, TimePassed: timePassed}
}

// appendKey appends to events the press or the release that key is of a key of the keyboard, and
// answers it.
func appendKey(events []inputEvent, key input.KeyEvent) []inputEvent {
	if key.Key.IsGamepadButton() {
		return events
	}
	if !key.Pressed {
		return append(events, inputEvent{Kind: engine.InputEventKeyRelease, Window: key.Window, Key: int32(key.Key)})
	}
	return append(events, inputEvent{
		Kind:          engine.InputEventKeyPress,
		Window:        key.Window,
		Key:           int32(key.Key),
		EditingAction: findEditingAction(key, runtime.GOOS),
		IsShiftHeld:   key.Modifiers&input.ModifierShift != 0,
		IsRepeat:      key.Repeat,

		PrintsOrEdits: key.Key.PrintsCharacter() || slices.Contains(keysThatEdit, key.Key),
	})
}

// collectedEvent is one event as it was collected: libs/ui's or, where key has a key, that
// key's, which FocusKeys says the meaning of as the input is taken.
type collectedEvent struct {
	inputEvent
	key input.KeyEvent
}
