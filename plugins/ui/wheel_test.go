package ui_test

import (
	"math"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// glideStepCount is how many Steps the default glide takes, and more.
const glideStepCount = 10

// wheelStripID is the ID of the strip declareWheelPage declares.
const wheelStripID gameID = 220

// declareWheelPage declares a page that scrolls, 100 high and 300 inside, with a strip in it,
// 100 wide and 200 inside, that scrolls sideways.
func declareWheelPage(tree tree) {
	tree.Add(0, tree.Vertical(
		tree.Horizontal(declarePanel(tree, red, 100, 50), declarePanel(tree, green, 100, 50)).ID(wheelStripID).ScrollX().Width(100),
		declarePanel(tree, blue, 20, 250),
	).ID(scrollListID).ScrollY().Width(100).Height(100))
}

// stepGlide steps until what glides is where it is headed.
func stepGlide(h *uitest.Harness[gameID]) {
	for range glideStepCount {
		h.Step()
	}
}

// expectScrolledTo fails t unless the last Step drew the area with id scrolled to want.
func expectScrolledTo(t *testing.T, h *uitest.Harness[gameID], id gameID, want m.Vec2) {
	t.Helper()
	if position := findScrollPosition(t, h, id); !(position.Distance(want) <= 0.001) {
		t.Errorf("the area %d is at %v, want %v", id, position, want)
	}
}

// newWheelPageHarness answers a harness of declareWheelPage, nothing gliding, with its window and
// the pointer on the strip.
func newWheelPageHarness(t *testing.T) (*uitest.Harness[gameID], platform.Window) {
	t.Helper()
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{InstantScroll: true})
	window := h.OpenWindow(windowSize)
	h.Declare(declareWheelPage)
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 5})
	return h, window
}

// findScrollPosition answers where the last Step drew the area with id scrolled to.
func findScrollPosition(t *testing.T, h *uitest.Harness[gameID], id gameID) m.Vec2 {
	t.Helper()
	area, ok := requireInspected(t, lastInspection(t, h), id).ScrollArea.Get()
	if !ok {
		t.Fatalf("the element %d is no scroll area", id)
	}
	return area.Position
}

// The pointer comes to the list in the update of the notch.
func TestANotchGlidesTheListUnderThePointer(t *testing.T) {
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree).Left(100)) })
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 105, Y: 50})
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 1}, true)

	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{})
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 60 - 60*(5.0/6)*(5.0/6)})
	stepGlide(h)
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 60})
	expectRect(t, h, firstScrollRowID, m.Rect{X: 100, Y: -60, Width: 20, Height: 20})

	h.KeyboardMouse().Scroll(window, platform.Point{Y: -1}, true)
	stepGlide(h)
	expectScrolledTo(t, h, scrollListID, m.Vec2{})
}

func TestTouchpadPointsMoveTheListInTheirUpdate(t *testing.T) {
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree)) })
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 50})
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 12}, false)
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 1.5}, false)

	h.Step()

	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 13.5})
}

func TestShiftTurnsTheWheelSideways(t *testing.T) {
	h, window := newWheelPageHarness(t)
	h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.5}, true)
	h.Step()
	expectScrolledTo(t, h, wheelStripID, m.Vec2{X: 30})
	// A system that turns it too sends it turned. It goes by the Shift held as it turned.
	h.KeyboardMouse().Scroll(window, platform.Point{X: 0.5}, true)
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.5}, true)
	h.KeyboardMouse().ReleaseKey(window, input.KeyLeftShift)
	h.Step()
	expectScrolledTo(t, h, wheelStripID, m.Vec2{X: 90})
	expectScrolledTo(t, h, scrollListID, m.Vec2{})

	h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.5}, true)
	h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
	h.Step()
	expectScrolledTo(t, h, wheelStripID, m.Vec2{X: 90})
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})
}

// Shift is pressed while no window has the focus, so no key of it is told of.
func TestShiftTurnsTheWheelOverAWindowWithoutTheFocus(t *testing.T) {
	h, window := newWheelPageHarness(t)
	h.SetFocused(window, false)
	h.KeyboardMouse().SetModifiers(input.ModifierShift | input.ModifierNumLock)
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.5}, true)
	h.Step()
	expectScrolledTo(t, h, wheelStripID, m.Vec2{X: 30})
	h.KeyboardMouse().SetModifiers(input.ModifierNumLock)
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 0.5}, true)
	h.Step()
	expectScrolledTo(t, h, wheelStripID, m.Vec2{X: 30})
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})
}

func TestTheWheelScrollsWhatItWasTurnedOver(t *testing.T) {
	for name, moveOff := range map[string]func(h *uitest.Harness[gameID], window platform.Window){
		"onto nothing": func(h *uitest.Harness[gameID], window platform.Window) {
			h.KeyboardMouse().MovePointer(window, platform.Point{X: 200, Y: 200})
		},
		"out of the window": func(h *uitest.Harness[gameID], _ platform.Window) { h.KeyboardMouse().MovePointerOut() },
	} {
		h, window := newWheelPageHarness(t)
		h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 60})
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 10}, false)
		moveOff(h, window)
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 10}, false)
		h.Step()
		if position := findScrollPosition(t, h, scrollListID); position != (m.Vec2{Y: 10}) {
			t.Errorf("moved off %s: the list is at %v, want it scrolled by the first alone", name, position)
		}
	}
}

// The position input has lies on the list all the same.
func TestTheWheelScrollsNothingWhileThePointerIsHiddenOrOutOfTheWindow(t *testing.T) {
	isHidden := false
	var window platform.Window
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{InstantScroll: true}, makeHidingPlugin(&window, &isHidden))
	window = h.OpenWindow(windowSize)
	h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree)) })
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 50})
	isHidden = true
	h.Step()
	scroll := func(want float32) {
		t.Helper()
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 10}, false)
		h.Step()
		expectScrolledTo(t, h, scrollListID, m.Vec2{Y: want})
	}
	scroll(0)

	isHidden = false
	h.Step()
	scroll(10)

	h.KeyboardMouse().MovePointerOut()
	scroll(10)
}

func TestTheWheelIsTheInterfacesOverAnyElement(t *testing.T) {
	var isTaken bool
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		isTaken = interactions.IsPointerTaken(platform.Window{})
	}))
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 20, 20)) })
	h.Step()
	for x, want := range map[float32]bool{5: true, 50: false} {
		h.KeyboardMouse().MovePointer(window, platform.Point{X: x, Y: 5})
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 1}, true)
		h.Step()
		if isTaken != want {
			t.Errorf("with the wheel at %v the pointer is taken: %v, want %v", x, isTaken, want)
		}
	}
}

func TestAConfigSetsTheStepAndTheGlide(t *testing.T) {
	cases := []struct {
		config *ui.Config
		// want is where the list is after each Step.
		want [3]float32
	}{
		{&ui.Config{ScrollStep: 20, ScrollGlide: time.Second / 30}, [3]float32{0, 15, 20}},
		{&ui.Config{ScrollStep: 20, InstantScroll: true}, [3]float32{20, 20, 20}},
	}
	for _, test := range cases {
		h := uitest.NewHarness[gameID](t)
		h.Spawn(nil, nil, test.config)
		window := h.OpenWindow(windowSize)
		h.Declare(func(tree tree) { tree.Add(0, declareScrollList(tree)) })
		h.Step()
		h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 50})
		h.KeyboardMouse().Scroll(window, platform.Point{Y: 1}, true)
		for _, want := range test.want {
			h.Step()
			expectScrolledTo(t, h, scrollListID, m.Vec2{Y: want})
		}
	}
}

func TestAConfigOfScrollingThatCannotBePanics(t *testing.T) {
	expectConfigPanics(t, map[string]ui.Config{
		"a step below zero":  {ScrollStep: -1},
		"a step that is NaN": {ScrollStep: float32(math.NaN())},
		"a glide below zero": {ScrollGlide: -1},
		"a coast below zero": {ScrollCoast: -1},
	})
}

// A log follows its end while its panel is disabled, and the player leaves it be.
func TestADisabledListIsScrolledByTheGameAlone(t *testing.T) {
	asked := float32(30)
	h, window := newWindowHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Overlay(declareScrollList(tree)).State(ui.VisualStateFlagDisabled, 0))
		if asked != 0 {
			tree.ScrollTo(scrollListID, m.Vec2{Y: asked})
		}
	})
	h.Step()
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})

	asked = 0
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 50})
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 1}, true)
	stepGlide(h)
	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 30})
}

// A layout that panics leaves the glide it would have stopped.
func TestALayoutThatPanicsLeavesTheGlides(t *testing.T) {
	h, window := newWindowHarness(t)
	h.ExpectError(func(logged error) bool { return strings.Contains(logged.Error(), "past what an int32 holds") })
	declare := func(tree tree) { tree.Add(0, declareScrollList(tree)) }
	h.Declare(declare)
	h.Step()
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 5, Y: 50})
	h.KeyboardMouse().Scroll(window, platform.Point{Y: 1}, true)
	h.Step()
	h.Declare(func(tree tree) {
		declare(tree)
		tree.ScrollTo(scrollListID, m.Vec2{})
		tree.Add(math.MaxInt32, declarePanel(tree, green, 10, 10).Layer(1))
	})
	h.Step()
	h.Declare(declare)
	stepGlide(h)

	expectScrolledTo(t, h, scrollListID, m.Vec2{Y: 60})
}
