package input_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestAHiddenPointerIsOutsideItsWindowWhileItIsFollowed(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.pump()
	h.takePublished()

	h.setHidden(window, true)
	h.expectPublished("hiding the pointer", input.PointerLeaveEvent{Window: window})
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, false)

	press := keyChange(window, input.KeyMouseLeft, true, 0)
	press.Position = platform.Point{X: 30, Y: 20}
	h.fake.report(
		pointerChange(input.ChangePointerMove, window, platform.Point{X: 30, Y: 20}),
		press,
		input.Change{Kind: input.ChangeScroll, Window: window, ScrollDelta: platform.Point{Y: 1}, ScrollLines: true, Position: platform.Point{X: 30, Y: 20}},
		pointerChange(input.ChangePointerLeave, window, platform.Point{}),
		pointerChange(input.ChangePointerEnter, window, platform.Point{X: 40, Y: 40}),
	)
	h.pump()
	h.expectPublished("the mouse while the pointer is hidden",
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 30, Y: 20}},
		input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: platform.Point{X: 30, Y: 20}},
	)
	h.expectPointer(window, platform.Point{X: 40, Y: 40}, false)

	h.setHidden(window, false)
	h.expectPublished("showing the pointer", input.PointerEnterEvent{Window: window})
	h.expectPointer(window, platform.Point{X: 40, Y: 40}, true)

	h.fake.report(pointerChange(input.ChangePointerMove, window, platform.Point{X: 41, Y: 43}))
	h.pump()
	h.expectPublished("the move once shown", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 41, Y: 43}, Delta: platform.Point{X: 1, Y: 3}})
}

func TestHidingAndShowingAPointerOutsideItsWindowPublishesNothing(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	other := h.open()
	h.fake.report(pointerChange(input.ChangePointerEnter, other, platform.Point{X: 1, Y: 1}))
	h.pump()
	h.takePublished()

	h.setHidden(window, true)
	h.expectPublished("hiding the pointer outside its window")
	h.expectPointer(other, platform.Point{X: 1, Y: 1}, true)

	h.fake.report(
		pointerChange(input.ChangePointerEnter, window, platform.Point{X: 2, Y: 2}),
		pointerChange(input.ChangePointerLeave, window, platform.Point{}),
	)
	h.pump()
	h.expectPublished("crossing the window while its pointer is hidden")

	h.setHidden(window, false)
	h.expectPublished("showing the pointer outside its window")
	h.expectPointer(window, platform.Point{X: 2, Y: 2}, false)
}

func TestAPointerHiddenBeforeItsWindowOpensNeverEntersIt(t *testing.T) {
	h := spawn(t, newFake())
	var window platform.Window
	h.pumpAfter(func(manager *platform.WindowManager, hiddenPointers *input.HiddenPointers) {
		window = manager.Open(platform.WindowEntry{})
		hiddenPointers.SetHidden(window, true)
		hiddenPointers.SetHidden(window, true)
	})
	h.takePublished()

	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 3, Y: 3}))
	h.pump()
	h.expectPublished("entering with the pointer hidden")
	h.expectPointer(window, platform.Point{X: 3, Y: 3}, false)

	h.setHidden(window, false)
	h.expectPublished("showing it", input.PointerEnterEvent{Window: window})
}

func TestALockedHiddenPointerPublishesNoMove(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(pointerChange(input.ChangePointerEnter, window, platform.Point{X: 10, Y: 10}))
	h.setCursorMode(window, platform.CursorModeLocked)
	h.setHidden(window, true)
	h.takePublished()

	h.fake.report(input.Change{Kind: input.ChangePointerMove, Window: window, Position: platform.Point{X: 300, Y: 300}, PointerDelta: platform.Point{X: 3, Y: 1}})
	h.pump()
	h.expectPublished("the locked move")
	h.expectPointer(window, platform.Point{X: 10, Y: 10}, false)
}

func TestAClosedWindowIsTakenOutOfHiddenPointers(t *testing.T) {
	h := spawn(t, newFake())
	kept := h.open()
	closed := h.open()
	h.setHidden(kept, true)
	h.setHidden(closed, true)
	h.close(closed)

	h.pumpAfter(func(manager *platform.WindowManager, hiddenPointers *input.HiddenPointers) {
		if hiddenPointers.IsHidden(closed) || !hiddenPointers.IsHidden(kept) {
			t.Errorf("the closed window is hidden %v and the open one %v, want the open one alone", hiddenPointers.IsHidden(closed), hiddenPointers.IsHidden(kept))
		}
		hiddenPointers.SetHidden(closed, true)
	})
	h.pumpAfter(func(manager *platform.WindowManager, hiddenPointers *input.HiddenPointers) {
		if hiddenPointers.IsHidden(closed) {
			t.Error("a window hidden after it closed stays hidden")
		}
	})
}

func TestHidingThePointerOfTheZeroWindowPanics(t *testing.T) {
	defer func() {
		if recover() == nil {
			t.Error("hiding the pointer of the zero Window did not panic")
		}
	}()
	(&input.HiddenPointers{}).SetHidden(platform.Window{}, true)
}
