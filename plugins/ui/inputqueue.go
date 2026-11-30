package ui

import (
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

// takeInput answers what happened, which is valid until the queue's lock is let go of,
// and empties the queue, the last update having been timePassed ago, and keys saying which
// keys navigate. Last in it is where the pointer is now, as state has it, in each
// window open in manager: movement is handled once an update, and neither a cursor the
// game moves nor a pointer that enters a window tells of a move.
func (q *inputQueue) takeInput(state *input.State, manager *platform.WindowManager, keys *focusKeys, timePassed time.Duration) engine.Input[platform.Window] {
	q.taken = q.taken[:0]
	for _, event := range q.events {
		if event.key.Key == input.KeyUnknown {
			q.taken = append(q.taken, event.inputEvent)
		} else {
			q.taken = q.navigation.appendKey(q.taken, event.key, keys)
		}
	}
	q.events = q.events[:0]
	var focused platform.Window
	q.lockedWindows = q.lockedWindows[:0]
	q.windows = manager.AppendWindows(q.windows[:0])
	for _, window := range q.windows {
		if !manager.IsOpen(window) {
			continue
		}
		if manager.IsFocused(window) {
			focused = window
		}
		q.taken = append(q.taken, inputEvent{
			Kind:     engine.InputEventPointerMove,
			Window:   window,
			Position: m.Vec2(state.PointerPosition(window)),
		})
		if manager.EffectiveCursorMode(window) == platform.CursorModeLocked {
			q.lockedWindows = append(q.lockedWindows, window)
		}
	}
	q.taken = q.navigation.appendLevels(q.taken, state, keys, focused)
	return engine.Input[platform.Window]{Events: q.taken, LockedWindows: q.lockedWindows, TimePassed: timePassed}
}

// collectedEvent is one event as it was collected: libs/ui's or, where key has a key, that
// key's, which FocusKeys says the meaning of as the input is taken.
type collectedEvent struct {
	inputEvent
	key input.KeyEvent
}
