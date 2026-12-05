package input_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// makeTouchChange makes a change of kind in window at position, as touch.
func makeTouchChange(kind input.ChangeKind, window platform.Window, position platform.Point) input.Change {
	change := pointerChange(kind, window, position)
	change.PointerKind = input.PointerKindTouch
	return change
}

// makeTouchPress makes a touch's press of KeyMouseLeft in window at position, or
// its release when pressed is false.
func makeTouchPress(window platform.Window, pressed bool, position platform.Point) input.Change {
	change := pressAt(window, input.KeyMouseLeft, pressed, position)
	change.PointerKind = input.PointerKindTouch
	return change
}

func TestATouchEntersAsItPressesAndLeavesAsItLifts(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.takePublished()

	h.fake.report(
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 30, Y: 20}),
		makeTouchPress(window, true, platform.Point{X: 30, Y: 20}),
	)
	h.pump()
	h.expectPublished("the touch",
		input.PointerEnterEvent{Window: window, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 30, Y: 20}, PointerKind: input.PointerKindTouch},
	)
	h.expectPointer(window, platform.Point{X: 30, Y: 20}, true)
	h.expectPointerKind(window, input.PointerKindTouch)

	h.fake.report(makeTouchChange(input.ChangePointerMove, window, platform.Point{X: 35, Y: 26}))
	h.pump()
	h.expectPublished("the drag", input.PointerMoveEvent{Window: window, Position: platform.Point{X: 35, Y: 26}, Delta: platform.Point{X: 5, Y: 6}, PointerKind: input.PointerKindTouch})

	h.fake.report(
		makeTouchPress(window, false, platform.Point{X: 35, Y: 26}),
		makeTouchChange(input.ChangePointerLeave, window, platform.Point{X: 35, Y: 26}),
	)
	h.pump()
	h.expectPublished("the lift",
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 35, Y: 26}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	)
	h.expectPointer(window, platform.Point{X: 35, Y: 26}, false)
	h.expectPointerKind(window, input.PointerKindTouch)
}

func TestATouchsLeaveWhileItsFingerIsDownMakesUpTheRelease(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(
		makeTouchChange(input.ChangePointerEnter, window, platform.Point{X: 30, Y: 20}),
		makeTouchPress(window, true, platform.Point{X: 30, Y: 20}),
		makeTouchChange(input.ChangePointerMove, window, platform.Point{X: 40, Y: 25}),
	)
	h.pump()
	h.takePublished()

	h.fake.report(makeTouchChange(input.ChangePointerLeave, window, platform.Point{X: 40, Y: 25}))
	h.pump()
	h.expectPublished("the cancel",
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true, Position: platform.Point{X: 40, Y: 25}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	)
	h.expectPointer(window, platform.Point{X: 40, Y: 25}, false)
	if h.state.IsHeld(input.KeyMouseLeft) {
		t.Error("KeyMouseLeft is held after the cancel")
	}
}

func TestAMouseLeavingWithItsButtonHeldReleasesNothing(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(
		pointerChange(input.ChangePointerEnter, window, platform.Point{X: 30, Y: 20}),
		pressAt(window, input.KeyMouseLeft, true, platform.Point{X: 30, Y: 20}),
	)
	h.pump()
	h.takePublished()

	h.fake.report(pointerChange(input.ChangePointerLeave, window, platform.Point{X: 30, Y: 20}))
	h.pump()
	h.expectPublished("the mouse's leave", input.PointerLeaveEvent{Window: window})
	if !h.state.IsHeld(input.KeyMouseLeft) {
		t.Error("the mouse's leave released KeyMouseLeft")
	}
	h.expectPointerKind(window, input.PointerKindMouse)
}
