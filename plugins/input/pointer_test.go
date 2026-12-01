package input_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestPointerMovesCoalesceIntoOneEventPerWindow(t *testing.T) {
	h := spawn(t, newFake())
	first := h.openFocused()
	second := h.open()
	h.takePublished()

	h.fake.report(
		pointerChange(input.ChangePointerEnter, first, platform.Point{X: 10, Y: 10}),
		pointerChange(input.ChangePointerMove, first, platform.Point{X: 12, Y: 10}),
		input.Change{Kind: input.ChangeScroll, Window: first, ScrollDelta: platform.Point{Y: -2}, ScrollLines: true, Position: platform.Point{X: 12, Y: 11}},
		pointerChange(input.ChangePointerMove, first, platform.Point{X: 15, Y: 14}),
		pointerChange(input.ChangePointerLeave, first, platform.Point{}),
		pointerChange(input.ChangePointerEnter, second, platform.Point{Y: 5}),
		pointerChange(input.ChangePointerMove, second, platform.Point{X: 1.5, Y: 6}),
		pointerChange(input.ChangePointerMove, second, platform.Point{X: 3, Y: 9}),
	)
	h.pump()
	want := []any{
		input.PointerEnterEvent{Window: first},
		input.ScrollEvent{Window: first, Delta: platform.Point{Y: -2}, Lines: true, Position: platform.Point{X: 12, Y: 11}},
		input.PointerMoveEvent{Window: first, Position: platform.Point{X: 15, Y: 14}, Delta: platform.Point{X: 5, Y: 4}},
		input.PointerLeaveEvent{Window: first},
		input.PointerEnterEvent{Window: second},
		input.PointerMoveEvent{Window: second, Position: platform.Point{X: 3, Y: 9}, Delta: platform.Point{X: 3, Y: 4}},
	}
	h.expectPublished("the run", want...)
	h.expectPointer(first, platform.Point{X: 15, Y: 14}, false)
	h.expectPointer(second, platform.Point{X: 3, Y: 9}, true)

	press := keyChange(second, input.KeyMouseLeft, true, 0)
	press.Position = platform.Point{X: 3, Y: 9}
	h.fake.report(
		press,
		pointerChange(input.ChangePointerMove, second, platform.Point{X: -4, Y: 9.5}),
		input.Change{
			Kind: input.ChangeScroll, Window: second, ScrollDelta: platform.Point{X: 0.5, Y: 12.5},
			Position: platform.Point{X: -5, Y: 9}, Modifiers: input.ModifierShift | input.ModifierNumLock,
		},
	)
	h.pump()
	want = []any{
		input.KeyEvent{Window: second, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 3, Y: 9}},
		input.PointerMoveEvent{Window: second, Position: platform.Point{X: -4, Y: 9.5}, Delta: platform.Point{X: -7, Y: 0.5}},
		input.ScrollEvent{
			Window: second, Delta: platform.Point{X: 0.5, Y: 12.5},
			Position: platform.Point{X: -5, Y: 9}, Modifiers: input.ModifierShift | input.ModifierNumLock,
		},
	}
	h.expectPublished("the drag", want...)
	// A scroll moves no pointer.
	h.expectPointer(second, platform.Point{X: -4, Y: 9.5}, true)
}

func TestTheFirstMoveInAWindowHasNoMotion(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()

	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 7, Y: 8}))
	h.pump()
	want := []any{input.PointerMoveEvent{Window: window, Position: platform.Point{X: 7, Y: 8}}}
	h.expectPublished("the run", want...)
	h.expectPointer(window, platform.Point{X: 7, Y: 8}, false)
}

func TestLosingFocusReleasesMouseButtonsAtThePointer(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()

	press := keyChange(window, input.KeyMouseLeft, true, 0)
	press.Position = platform.Point{X: 4, Y: 5}
	h.fake.report(
		pointerChange(input.ChangePointerEnter, window, platform.Point{X: 4, Y: 5}),
		press,
		pointerChange(input.ChangePointerMove, window, platform.Point{X: 8, Y: 6}),
		keyChange(window, input.KeyA, true, 0),
	)
	h.fake.reportFocus(window, false)
	h.pump()
	want := []any{
		platform.FocusEvent{Window: window},
		input.PointerEnterEvent{Window: window},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 4, Y: 5}},
		input.PointerMoveEvent{Window: window, Position: platform.Point{X: 8, Y: 6}, Delta: platform.Point{X: 4, Y: 1}},
		input.KeyEvent{Window: window, Key: input.KeyA, Pressed: true},
		input.KeyEvent{Window: window, Key: input.KeyA, MadeUp: true},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true, Position: platform.Point{X: 8, Y: 6}},
	}
	h.expectPublished("the run", want...)
}

func TestAClosedWindowForgetsItsPointer(t *testing.T) {
	h := spawn(t, newFake())
	closedByTheApplication := h.openFocused()
	closedByItself := h.open()
	h.fake.report(
		pointerChange(input.ChangePointerEnter, closedByTheApplication, platform.Point{X: 1, Y: 2}),
		pointerChange(input.ChangePointerLeave, closedByTheApplication, platform.Point{}),
		pointerChange(input.ChangePointerEnter, closedByItself, platform.Point{X: 3, Y: 4}),
	)
	h.pump()
	h.expectPointer(closedByTheApplication, platform.Point{X: 1, Y: 2}, false)
	h.expectPointer(closedByItself, platform.Point{X: 3, Y: 4}, true)

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: closedByItself})
	h.close(closedByTheApplication)
	h.expectPointer(closedByTheApplication, platform.Point{}, false)
	h.expectPointer(closedByItself, platform.Point{}, false)
}

func TestTheZeroWindowReadsTheOnlyWindow(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 6, Y: 7}))
	h.pump()

	h.expectPointer(platform.Window{}, platform.Point{X: 6, Y: 7}, true)
}

func TestTheZeroWindowPanicsUnlessOneWindowIsKnown(t *testing.T) {
	h := spawn(t, newFake())
	expectZeroWindowPanics(t, h, "no window")

	h.openFocused()
	h.open()
	expectZeroWindowPanics(t, h, "two windows")
}

// expectZeroWindowPanics checks that each pointer getter given the zero Window
// panics, with the windows known as known says.
func expectZeroWindowPanics(t *testing.T, h *harness, known string) {
	t.Helper()
	getters := map[string]func(){
		"PointerPosition": func() { h.state.PointerPosition(platform.Window{}) },
		"IsPointerInside": func() { h.state.IsPointerInside(platform.Window{}) },
	}
	for name, getter := range getters {
		func() {
			defer func() {
				if recover() == nil {
					t.Errorf("%s of the zero window with %s did not panic", name, known)
				}
			}()
			getter()
		}()
	}
}

func TestALockedPointerStaysAndItsDeltaCarriesTheMotion(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.pump()
	h.takePublished()

	h.setCursorMode(window, platform.CursorModeLocked)
	h.fake.report(
		input.Change{Kind: input.ChangePointerMove, Window: window, Position: platform.Point{X: 300, Y: 300}, PointerDelta: platform.Point{X: 3, Y: 1}},
		input.Change{Kind: input.ChangePointerMove, Window: window, Position: platform.Point{X: 301, Y: 300}, PointerDelta: platform.Point{X: 2, Y: -4}},
	)
	h.pump()
	want := []any{input.PointerMoveEvent{Window: window, Position: platform.Point{X: 10, Y: 10}, Delta: platform.Point{X: 5, Y: -3}}}
	h.expectPublished("moving while locked", want...)
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, true)

	h.setCursorMode(window, platform.CursorModeNormal)
	h.fake.report(
		input.Change{Kind: input.ChangePointerMove, Window: window, Position: platform.Point{X: 12, Y: 10}, PointerDelta: platform.Point{X: 40, Y: 40}},
	)
	h.pump()
	want = []any{input.PointerMoveEvent{Window: window, Position: platform.Point{X: 12, Y: 10}, Delta: platform.Point{X: 2}}}
	h.expectPublished("moving once unlocked", want...)
}

func TestTheCursorPositionMovesThePointerWithoutAMove(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 1, Y: 2}))
	h.pump()
	h.takePublished()

	h.setCursorPosition(window, platform.Point{X: 7, Y: 8})
	h.expectPublished("setting the cursor position")
	h.expectPointer(window, platform.Point{X: 7, Y: 8}, true)

	h.pump()
	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 10, Y: 8}))
	h.pump()
	h.expectPublished("the move after it", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 10, Y: 8}, Delta: platform.Point{X: 3}})
}

func TestTheCursorMovedToOnePositionInEveryRunIsSeenBeforeEachRunsMoves(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 50, Y: 50}))
	h.pump()
	h.takePublished()

	for range 2 {
		h.fake.report(
			pointerChange(input.ChangePointerMove, window, platform.Point{X: 104, Y: 100}),
			pointerChange(input.ChangePointerMove, window, platform.Point{X: 110, Y: 100}),
		)
		h.setCursorPosition(window, platform.Point{X: 100, Y: 100})
		h.expectPublished("moving away from where the cursor was moved to", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 110, Y: 100}, Delta: platform.Point{X: 10}})
	}
}
