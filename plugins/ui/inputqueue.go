package ui

import (
	"runtime"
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
	// focusedWindow is the window that had the focus as the input was last taken, zero for
	// none.
	focusedWindow platform.Window
	// taken, lockedWindows and windows are takeInput's, kept for their capacity.
	taken         []inputEvent
	lockedWindows []platform.Window
	windows       []platform.Window
}

// collect puts event behind those collected since the last update. The end of the focused
// window is a loss of the focus too, which platform tells of in no event of its own: input
// releases every button then.
func (q *inputQueue) collect(event collectedEvent) {
	q.events = append(q.events, event)
	if event.Kind == engine.InputEventWindowClose && event.Window == q.focusedWindow {
		q.events = append(q.events, collectedEvent{inputEvent: inputEvent{Kind: engine.InputEventFocusLoss, Window: event.Window}})
	}
}

// takeInput answers what happened in timePassed, which is valid until the queue's lock is let
// go of, and empties the queue, keys saying which keys navigate. Last in it, but for what is
// held to navigate, is where the pointer is now, as state has it, in each window open in manager:
// movement is handled once an update, and neither a cursor the
// game moves nor a pointer that enters a window tells of a move. A scroll is there too, as it
// tells of no place, and sideways where Shift is held now.
func (q *inputQueue) takeInput(state *input.State, manager *platform.WindowManager, keys *focusKeys, timePassed time.Duration) engine.Input[platform.Window] {
	q.taken = q.taken[:0]
	isShiftHeld := state.IsHeld(input.KeyLeftShift) || state.IsHeld(input.KeyRightShift)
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
		taken := event.inputEvent
		if taken.Kind == engine.InputEventPress {
			lastKey = input.KeyUnknown
		}
		if taken.Kind == engine.InputEventScroll {
			taken.Position = m.Vec2(state.PointerPosition(taken.Window))
			if isShiftHeld {
				taken.ScrollDelta = m.Vec2{X: taken.ScrollDelta.X + taken.ScrollDelta.Y}
			}
		}
		q.taken = append(q.taken, taken)
	}
	q.events = q.events[:0]
	q.focusedWindow = platform.Window{}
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
			q.focusedWindow = window
		}
		if manager.EffectiveCursorMode(window) == platform.CursorModeLocked {
			q.lockedWindows = append(q.lockedWindows, window)
		}
	}
	q.taken = q.navigation.appendLevels(q.taken, state, keys, q.focusedWindow, timePassed)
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
	})
}

// collectedEvent is one event as it was collected: libs/ui's or, where key has a key, that
// key's, which FocusKeys says the meaning of as the input is taken.
type collectedEvent struct {
	inputEvent
	key input.KeyEvent
}
