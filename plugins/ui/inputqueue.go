package ui

import (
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
	events []inputEvent
	// lockedWindows and windows are takeInput's, kept for their capacity.
	lockedWindows []platform.Window
	windows       []platform.Window
}

// takeInput answers what happened, which is valid until the queue's lock is let go of,
// and empties the queue. Last in it is where the pointer is now, as state has it, in each
// window open in manager: movement is handled once an update, and neither a cursor the
// game moves nor a pointer that enters a window tells of a move.
func (q *inputQueue) takeInput(state *input.State, manager *platform.WindowManager) engine.Input[platform.Window] {
	q.lockedWindows = q.lockedWindows[:0]
	q.windows = manager.AppendWindows(q.windows[:0])
	for _, window := range q.windows {
		if !manager.IsOpen(window) {
			continue
		}
		q.events = append(q.events, inputEvent{
			Kind:     engine.InputEventPointerMove,
			Window:   window,
			Position: m.Vec2(state.PointerPosition(window)),
		})
		if manager.EffectiveCursorMode(window) == platform.CursorModeLocked {
			q.lockedWindows = append(q.lockedWindows, window)
		}
	}
	taken := q.events
	q.events = q.events[:0]
	return engine.Input[platform.Window]{Events: taken, LockedWindows: q.lockedWindows}
}
