package ui_test

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// stepKinds runs one update and frame, and answers the kinds of what the update told but for
// hovering, in their order.
func stepKinds(h *uitest.Harness[gameID]) []ui.InteractionKind {
	h.Step()
	return findKinds(lastInteractions(h))
}

// expectKinds fails t unless the next update tells of want alone, as the situation is.
func expectKinds(t *testing.T, h *uitest.Harness[gameID], situation string, want ...ui.InteractionKind) {
	t.Helper()
	if got := stepKinds(h); !slices.Equal(got, want) {
		t.Errorf("%s: told of %v, want %v", situation, got, want)
	}
}

// declareDragScreen declares a panel that is dragged, with ID 1, and one to drop it on, with
// ID 2.
func declareDragScreen(tree tree) {
	tree.Add(0, tree.Horizontal(
		declarePanel(tree, red, 20, 20).ID(1).Draggable(),
		declarePanel(tree, green, 20, 20).ID(2),
	))
}

func TestADragIsToldOfUpdateByUpdateAndShownInTheOneItHappensIn(t *testing.T) {
	var position m.Vec2
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		if drag, ok := interactions.Has(1, ui.InteractionDrag, ui.ButtonLeft); ok {
			position = position.Add(drag.Movement)
		}
		if drag, ok := interactions.Has(1, ui.InteractionDragEnd, ui.ButtonLeft); ok {
			position = position.Add(drag.Movement)
		}
	}))
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Pivot: topLeft, Zoom: 2})
		tree.Add(0, declarePanel(tree, red, 20, 20).ID(1).Draggable().Left(position.X).Top(position.Y))
	})
	h.Step()
	h.Drag(1, platform.Point{X: 10, Y: 6})

	expectKinds(t, h, "dragged", ui.InteractionDown, ui.InteractionDragStart, ui.InteractionDrag)
	// Two points are one unit.
	expectRect(t, h, 1, m.Rect{X: 5, Y: 3, Width: 20, Height: 20})

	expectKinds(t, h, "the pointer still", ui.InteractionDrag)
	expectRect(t, h, 1, m.Rect{X: 5, Y: 3, Width: 20, Height: 20})

	h.KeyboardMouse().MovePointer(window, platform.Point{X: 40, Y: 40})
	h.Drop()
	expectKinds(t, h, "dropped", ui.InteractionDragEnd, ui.InteractionUp)
	expectRect(t, h, 1, m.Rect{X: 10, Y: 10, Width: 20, Height: 20})
	expectKinds(t, h, "after it")
}

func TestADragTellsOfItsDropTarget(t *testing.T) {
	h := newHarness(t)
	h.Declare(declareDragScreen)
	h.Step()
	h.DragOnto(1, 2)
	h.Step()
	h.Drop()
	h.Step()

	told := lastInteractions(h)
	if len(told) != 2 || told[0].DropTarget != m.Some[gameID](2) || told[0].PressPosition != (m.Vec2{X: 10, Y: 10}) {
		t.Errorf("the drop is told of as %+v, want it on the second panel", told)
	}
}

func TestADragThatOutlivesItsElementEndsWithNoClick(t *testing.T) {
	isGone := false
	h := newHarness(t)
	h.Declare(func(tree tree) {
		if !isGone {
			declareDragScreen(tree)
		}
	})
	h.Step()
	h.Drag(1, platform.Point{X: 10})
	h.Step()

	isGone = true
	expectKinds(t, h, "as it goes", ui.InteractionDrag)
	expectKinds(t, h, "once gone", ui.InteractionDrag)
	if rect := lastInteractions(h)[0].Rect; rect != (m.Rect{Width: 20, Height: 20}) {
		t.Errorf("its rectangle is told as %+v, want the last it had", rect)
	}
	h.Drop()
	expectKinds(t, h, "released", ui.InteractionDragEnd, ui.InteractionUp)
}

// input releases the button after the focus is lost, which is no Up and no Click.
func TestAHoldWhoseWindowLosesTheFocusIsCancelled(t *testing.T) {
	for _, isDragged := range []bool{false, true} {
		h, window := newWindowHarness(t)
		h.Declare(declareDragScreen)
		h.Step()
		if isDragged {
			h.Drag(1, platform.Point{X: 8})
		} else {
			pressAt(h, window, 5, 5)
		}
		h.Step()

		h.SetFocused(window, false)
		expectKinds(t, h, "the focus lost", ui.InteractionCancel)
		expectKinds(t, h, "after it")

		h.SetFocused(window, true)
		expectKinds(t, h, "the focus back")
		expectClicked(t, h, window, 5, 5, 1)
	}
}

// What happened before the focus was lost did, in whatever update.
func TestAClickInTheUpdateThatLosesTheFocusIsOneAndAPressIsCancelled(t *testing.T) {
	h, window := newWindowHarness(t)
	h.Declare(declareDragScreen)
	h.Step()
	clickAt(h, window, 5, 5)
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.SetFocused(window, false)
	expectKinds(t, h, "clicked, pressed and the focus lost",
		ui.InteractionDown, ui.InteractionUp, ui.InteractionClick, ui.InteractionDown, ui.InteractionCancel)
}

// Every button is released as any window loses the focus, whichever it is held in.
func TestAHoldInAnotherWindowThanTheOneThatLosesTheFocusIsCancelled(t *testing.T) {
	for _, closes := range []bool{false, true} {
		var focused platform.Window
		isClosing := false
		h := uitest.NewHarness[gameID](t)
		h.Spawn(nil, nil, nil, makeClosingPlugin(&focused, &isClosing))
		window := h.OpenWindow(windowSize)
		focused = h.OpenWindow(windowSize)
		h.Declare(declareDragScreen)
		h.Step()
		pressAt(h, window, 5, 5)
		expectKinds(t, h, "pressed", ui.InteractionDown)

		if closes {
			isClosing = true
			h.Step()
			isClosing = false
		} else {
			h.SetFocused(focused, false)
		}
		var kinds []ui.InteractionKind
		for range 3 {
			kinds = append(kinds, stepKinds(h)...)
		}
		if !slices.Equal(kinds, []ui.InteractionKind{ui.InteractionCancel}) {
			t.Errorf("the focused window closed: %v: told of %v, want a cancel alone", closes, kinds)
		}
	}
}

// A window closed that has no focus takes none of the holds of the others.
func TestAHoldOutlivesAWindowThatHasNoFocus(t *testing.T) {
	var other platform.Window
	isClosing := false
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeClosingPlugin(&other, &isClosing))
	other = h.OpenWindow(windowSize)
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Window: window, Pivot: topLeft})
		declareDragScreen(tree)
	})
	h.Step()
	pressAt(h, window, 5, 5)
	expectKinds(t, h, "pressed", ui.InteractionDown)

	isClosing = true
	h.Step()
	isClosing = false
	expectKinds(t, h, "the other closed")
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	expectKinds(t, h, "released", ui.InteractionUp, ui.InteractionClick)
}

// A window may be pressed in before it gains the focus the press gives it.
func TestAHoldOutlivesAGainOfTheFocus(t *testing.T) {
	h, window := newWindowHarness(t)
	h.Declare(declareDragScreen)
	h.Step()
	h.SetFocused(window, false)
	h.Step()
	pressAt(h, window, 5, 5)
	expectKinds(t, h, "pressed", ui.InteractionDown)

	h.SetFocused(window, true)
	expectKinds(t, h, "the focus gained")
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	expectKinds(t, h, "released", ui.InteractionUp, ui.InteractionClick)
}

func TestAHoldWhoseWindowLocksTheCursorIsCancelled(t *testing.T) {
	isLocked := false
	h, window := newWindowHarness(t, makeLockingPlugin(&isLocked))
	h.Declare(declareDragScreen)
	h.Step()
	pressAt(h, window, 5, 5)
	expectKinds(t, h, "pressed", ui.InteractionDown)

	isLocked = true
	expectKinds(t, h, "locked", ui.InteractionCancel)
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	expectKinds(t, h, "released")
}

func TestAHoldWhoseElementIsDisabledIsCancelledAndNotShown(t *testing.T) {
	isDisabled := false
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) {
		button := tree.Button(1, declareStatePanel(tree)).Width(40)
		if isDisabled {
			button.State(ui.VisualStateFlagDisabled, 0)
		}
		tree.Add(0, button)
	})
	h.Step()
	pressAt(h, window, 5, 5)
	expectKinds(t, h, "pressed", ui.InteractionDown)

	isDisabled = true
	// It is laid out disabled, and the input of the next update finds it so.
	expectKinds(t, h, "as it is disabled")
	expectKinds(t, h, "disabled", ui.InteractionCancel)
	isDisabled = false
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 200})
	h.Step()
	h.Step()
	if colors := frameColors(lastFrame(t, h)); !slices.Equal(colors, []m.Color{red}) {
		t.Errorf("after the cancel it is drawn %v, want it as it was", colors)
	}
	h.KeyboardMouse().ReleaseKey(window, input.KeyMouseLeft)
	expectKinds(t, h, "released")
}

func TestADoubleClickIsToldOfWithinTheTimeAsUpdatesCountIt(t *testing.T) {
	for _, test := range []struct {
		config    *ui.Config
		stepCount int
		want      bool
	}{
		{nil, 1, true},
		{nil, 29, true},
		{nil, 31, false},
		{&ui.Config{DoubleClickTime: 200 * time.Millisecond}, 11, true},
		{&ui.Config{DoubleClickTime: 200 * time.Millisecond}, 13, false},
	} {
		h := uitest.NewHarness[gameID](t)
		h.Spawn(nil, nil, test.config)
		h.OpenWindow(windowSize)
		h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20).ID(1)) })
		h.Step()
		h.Click(1)
		for range test.stepCount {
			h.Step()
		}
		h.Click(1)
		kinds := stepKinds(h)
		if got := kinds[len(kinds)-1] == ui.InteractionDoubleClick; got != test.want {
			t.Errorf("a click %d updates after another, with %+v, is double: %v, want %v", test.stepCount, test.config, got, test.want)
		}
	}
}

func TestADragStartsPastTheThresholdOfTheConfig(t *testing.T) {
	for _, test := range []struct {
		config   *ui.Config
		movement float32
		want     bool
	}{
		{nil, 4, false},
		{nil, 5, true},
		{&ui.Config{DragThreshold: 1}, 2, true},
		{&ui.Config{DragThreshold: 10}, 10, false},
	} {
		h := uitest.NewHarness[gameID](t)
		h.Spawn(nil, nil, test.config)
		h.OpenWindow(windowSize)
		h.Declare(declareDragScreen)
		h.Step()
		h.Drag(1, platform.Point{X: test.movement})
		if got := len(stepKinds(h)) > 1; got != test.want {
			t.Errorf("moved by %v, with %+v, it is dragged: %v, want %v", test.movement, test.config, got, test.want)
		}
	}
}
