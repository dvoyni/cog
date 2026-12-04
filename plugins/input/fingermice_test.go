package input_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// expectPointerKind checks the kind that drove window's pointer last against
// want.
func (h *harness) expectPointerKind(window platform.Window, want input.PointerKind) {
	h.t.Helper()
	if got := h.state.PointerKind(window); got != want {
		h.t.Errorf("the pointer of %v was driven last by kind %v, want %v", window, got, want)
	}
}

// pressAt is a press or release of key in window, at position.
func pressAt(window platform.Window, key input.Key, pressed bool, position platform.Point) input.Change {
	change := keyChange(window, key, pressed, 0)
	change.Position = position
	return change
}

func TestAFingerMousesPointerIsInsideOnlyWhileItsLeftButtonIsHeld(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.pump()
	h.takePublished()

	h.setFingerMouse(window, true)
	h.expectPublished("turning the finger mouse on", input.PointerLeaveEvent{Window: window})
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, false)

	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 30, Y: 20}))
	h.pump()
	h.expectPublished("a hover move")
	if h.state.IsPointerInside(window) {
		t.Error("a hover move put the pointer inside")
	}

	h.fake.report(pressAt(window, input.KeyMouseLeft, true, platform.Point{X: 30, Y: 20}))
	h.pump()
	h.expectPublished("the press",
		input.PointerEnterEvent{Window: window, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 30, Y: 20}, PointerKind: input.PointerKindTouch},
	)
	h.expectPointer(window, platform.Point{X: 30, Y: 20}, true)
	h.expectPointerKind(window, input.PointerKindTouch)

	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 35, Y: 26}))
	h.pump()
	h.expectPublished("the drag", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 35, Y: 26}, Delta: platform.Point{X: 5, Y: 6}, PointerKind: input.PointerKindTouch})

	h.fake.report(pressAt(window, input.KeyMouseLeft, false, platform.Point{X: 35, Y: 26}))
	h.pump()
	h.expectPublished("the release",
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 35, Y: 26}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	)
	h.expectPointer(window, platform.Point{X: 35, Y: 26}, false)
	h.expectPointerKind(window, input.PointerKindTouch)
}

func TestAFingerMousesRightButtonAndWheelAreAMousesAndEnterNothing(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.setFingerMouse(window, true)
	h.takePublished()

	h.fake.report(
		pressAt(window, input.KeyMouseRight, true, platform.Point{X: 10, Y: 10}),
		input.Change{Kind: input.ChangeScroll, Window: window, ScrollDelta: platform.Point{Y: 1}, ScrollLines: true, Position: platform.Point{X: 10, Y: 10}},
		pressAt(window, input.KeyMouseRight, false, platform.Point{X: 10, Y: 10}),
	)
	h.pump()
	h.expectPublished("the right button and the wheel",
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Position: platform.Point{X: 10, Y: 10}, PointerKind: input.PointerKindTouch},
		input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: platform.Point{X: 10, Y: 10}},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Position: platform.Point{X: 10, Y: 10}, PointerKind: input.PointerKindTouch},
	)
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, false)
}

func TestTurningAFingerMouseOffPutsThePointerBackAtTheMouse(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	other := h.open()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.setFingerMouse(window, true)
	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 50, Y: 40}))
	h.pump()
	h.takePublished()

	h.setFingerMouse(window, false)
	h.expectPublished("turning the finger mouse off", input.PointerEnterEvent{Window: window})
	h.expectPointer(window, platform.Point{X: 50, Y: 40}, true)
	h.expectPointerKind(window, input.PointerKindMouse)

	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 51, Y: 42}))
	h.pump()
	h.expectPublished("a move once off", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 51, Y: 42}, Delta: platform.Point{X: 1, Y: 2}})

	h.setFingerMouse(other, true)
	h.expectPublished("turning another window's finger mouse on")
	h.expectPointer(window, platform.Point{X: 51, Y: 42}, true)
}

func TestTurningAFingerMouseOffOutsideItsWindowPublishesNothing(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.setFingerMouse(window, true)
	h.setFingerMouse(window, false)
	h.expectPublished("turning the finger mouse on and off outside its window")
	h.expectPointer(window, platform.Point{}, false)
}

func TestAFingerMouseTurnedOnWhileItsLeftButtonIsHeldStaysInsideUntilTheRelease(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(
		pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}),
		pressAt(window, input.KeyMouseLeft, true, platform.Point{X: 10, Y: 10}),
	)
	h.pump()
	h.takePublished()

	h.setFingerMouse(window, true)
	h.expectPublished("turning the finger mouse on with the button held")
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, true)

	h.fake.report(pressAt(window, input.KeyMouseLeft, false, platform.Point{X: 10, Y: 10}))
	h.pump()
	h.expectPublished("the release",
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 10, Y: 10}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	)
}

func TestALostFocusLiftsAFingerMousesFinger(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.setFingerMouse(window, true)
	h.fake.report(pressAt(window, input.KeyMouseLeft, true, platform.Point{X: 12, Y: 14}))
	h.pump()
	h.takePublished()

	h.fake.reportFocus(window, false)
	h.pump()
	h.expectPublished("losing the focus",
		platform.FocusEvent{Window: window, Focused: false},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true, Position: platform.Point{X: 12, Y: 14}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	)
	h.expectPointer(window, platform.Point{X: 12, Y: 14}, false)
}

func TestAClosedWindowIsTakenOutOfFingerMice(t *testing.T) {
	h := spawn(t, newFake())
	kept := h.open()
	closed := h.open()
	h.setFingerMouse(kept, true)
	h.setFingerMouse(closed, true)
	h.close(closed)

	h.pumpAfterFingerMice(func(fingerMice *input.FingerMice) {
		if fingerMice.IsFingerMouse(closed) || !fingerMice.IsFingerMouse(kept) {
			t.Errorf("the closed window is a finger mouse %v and the open one %v, want the open one alone", fingerMice.IsFingerMouse(closed), fingerMice.IsFingerMouse(kept))
		}
		fingerMice.SetFingerMouse(closed, true)
	})
	h.pumpAfterFingerMice(func(fingerMice *input.FingerMice) {
		if fingerMice.IsFingerMouse(closed) {
			t.Error("a window made a finger mouse after it closed stays one")
		}
	})
}

func TestMakingTheZeroWindowsMouseAFingerMousePanics(t *testing.T) {
	defer func() {
		if recover() == nil {
			t.Error("making the zero Window's mouse a finger mouse did not panic")
		}
	}()
	(&input.FingerMice{}).SetFingerMouse(platform.Window{}, true)
}

// An agent's tap in a finger mouse's window, a move, key_down and key_up of
// the left button, publishes what a player's does there: the enter and the
// press, then the release and the leave.
func TestAnAgentsTapOnAFingerMouseArrivesAsAPlayers(t *testing.T) {
	player := spawnSources(t)
	player.setFingerMouse(player.second, true)
	player.keyboardMouse.MovePointer(player.second, platform.Point{X: 10, Y: 20})
	player.keyboardMouse.PressKey(player.second, input.KeyMouseLeft)
	player.keyboardMouse.ReleaseKey(player.second, input.KeyMouseLeft)
	want := [][]any{player.pumpRun()}

	agent := spawnSources(t)
	agent.setFingerMouse(agent.second, true)
	result := agent.send(
		input.SendStep{Kind: "move", Window: "second", X: 10, Y: 20},
		input.SendStep{Kind: "key_down", Key: input.KeyMouseLeft},
		input.SendStep{Kind: "key_up", Key: input.KeyMouseLeft},
	)
	expectAnswered(t, "a tap", result)
	expectRuns(t, "a tap", result.runs, want)
	wantRun := []any{
		input.PointerEnterEvent{Window: agent.second, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: agent.second, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 10, Y: 20}, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: agent.second, Key: input.KeyMouseLeft, Position: platform.Point{X: 10, Y: 20}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: agent.second},
	}
	expectRuns(t, "a tap", result.runs, [][]any{wantRun})
}
