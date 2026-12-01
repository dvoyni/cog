package ui_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// newListNavigator answers a navigator in front of the scroll list, whose rows are focusable and
// the first of them focused. uiConfig is ui's.
func newListNavigator(t *testing.T, uiConfig *ui.Config, plugins ...kernel.Plugin) *navigator {
	t.Helper()
	n := newNavigator(t, uiConfig, plugins...)
	asks := true
	n.Harness.Declare(func(tree tree) {
		list := tree.Vertical().ID(scrollListID).ScrollY().MaxHeight(100)
		for row := range gameID(20) {
			list.Children(declarePanel(tree, red, 20, 20).ID(firstScrollRowID + row).Focusable())
		}
		tree.Add(0, list)
		if asks {
			tree.Focus(firstScrollRowID)
			asks = false
		}
	})
	n.stepAndExpect(firstScrollRowID)
	return n
}

// expectListAt fails the test unless the last Step drew the list scrolled to want.
func (n *navigator) expectListAt(want float32) {
	n.t.Helper()
	expectScrolledTo(n.t, n.Harness, scrollListID, m.Vec2{Y: want})
}

// A step is a 60th of a second, so at 600 points a second the stick at its end scrolls 10.
func TestTheRightStickScrollsTheListAroundFocus(t *testing.T) {
	n := newListNavigator(t, &ui.Config{StickScrollSpeed: 600})
	steps := []struct{ push, want float32 }{
		{1, 10}, {1, 20}, {0.75, 25}, {0.5, 25}, {-0.5, 25}, {-0.75, 20}, {-1, 10}, {0, 10}, {-1, 0}, {-1, 0},
	}
	for _, step := range steps {
		n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, step.push)
		n.stepAndExpect(firstScrollRowID)
		n.expectListAt(step.want)
	}
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, 0)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightX, 1)
	n.stepAndExpect(firstScrollRowID)
	n.expectListAt(0)
}

func TestAConfigSetsHowAStickScrolls(t *testing.T) {
	cases := []struct {
		config *ui.Config
		// want is how far a Step scrolls with the stick pushed by 0.6, and wantAtEnd at its end.
		want, wantAtEnd float32
	}{
		{&ui.Config{}, 0.2 * 800.0 / 60, 800.0 / 60},
		{&ui.Config{StickThreshold: 0.2}, 0.5 * 800.0 / 60, 800.0 / 60},
		{&ui.Config{StickThreshold: 0.6, StickScrollSpeed: 1200}, 0, 20},
		{&ui.Config{StickThreshold: 1}, 0, 0},
	}
	for _, test := range cases {
		n := newListNavigator(t, test.config)
		n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, 0.6)
		n.Step()
		n.expectListAt(test.want)
		n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, 1)
		n.Step()
		n.expectListAt(test.want + test.wantAtEnd)
	}
}

func TestTheGameBindsTheStickThatScrolls(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	n := newListNavigator(t, &ui.Config{StickScrollSpeed: 600}, makeFocusKeysPlugin(&change))
	change = func(keys ui.WriteFocusKeys) {
		if keys.ScrollStick() != ui.StickRight {
			t.Errorf("stick %v scrolls unless the game binds it, want the right one", keys.ScrollStick())
		}
		keys.SetScrollStick(ui.StickLeft)
		keys.SetMoveStick(ui.StickNone)
	}
	n.Step()
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, 1)
	n.stepAndExpect(firstScrollRowID)
	n.expectListAt(0)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftY, 1)
	n.stepAndExpect(firstScrollRowID)
	n.expectListAt(10)

	change = func(keys ui.WriteFocusKeys) { keys.SetScrollStick(ui.StickNone) }
	n.Step()
	n.expectListAt(20)
	n.Step()
	n.expectListAt(20)
}

func TestTheStickOfTheOneGamepadTheGameNamesAloneScrolls(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	var connected []input.Gamepad
	n := newListNavigator(t, &ui.Config{StickScrollSpeed: 600}, makeFocusKeysPlugin(&change), testPlugin{name: "gamepads", init: func(configurator *kernel.Configurator) {
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event input.GamepadConnectedEvent) (input.GamepadConnectedEvent, kernel.JobHandle) {
			connected = append(connected, event.Gamepad)
			return event, in
		})
	}})
	second := n.Gamepads().Connect(input.GamepadTypeSwitch, "second")
	n.Step()
	change = func(keys ui.WriteFocusKeys) { keys.SetGamepad(connected[1]) }
	n.Step()
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, 1)
	n.Step()
	n.expectListAt(0)
	n.Gamepads().MoveAxis(second, input.GamepadAxisRightY, 1)
	n.Step()
	n.expectListAt(10)
}

func TestAStickThatScrollsAWindowThatLosesTheKeysIsPushedAnew(t *testing.T) {
	n := newListNavigator(t, &ui.Config{StickScrollSpeed: 600})
	push := func(value float32) {
		n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightY, value)
		n.Step()
	}
	push(1)
	n.expectListAt(10)
	n.SetFocused(n.window, false)
	n.Step()
	n.expectListAt(10)
	n.SetFocused(n.window, true)
	n.Step()
	push(1)
	n.expectListAt(10)
	push(0)
	push(1)
	n.expectListAt(20)

	// Straight to another window and back, though that window has no focus.
	n.OpenWindow(windowSize)
	n.Step()
	n.SetFocused(n.window, true)
	n.Step()
	push(1)
	n.expectListAt(20)

	// One pushed while no window has the keys scrolls none of them later either.
	push(0)
	n.SetFocused(n.window, false)
	push(1)
	n.SetFocused(n.window, true)
	n.Step()
	n.expectListAt(20)
}

func TestThePageActionsScrollTheListAroundFocusWhereTheGameBindsThem(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	n := newListNavigator(t, &ui.Config{InstantScroll: true}, makeFocusKeysPlugin(&change))
	change = func(keys ui.WriteFocusKeys) {
		for _, action := range []ui.NavigationAction{ui.NavigationPageUp, ui.NavigationPageDown} {
			if got := slices.Collect(keys.Keys(action)); len(got) != 0 {
				t.Errorf("action %d is bound to %v unless the game binds it", action, got)
			}
		}
		keys.SetKeys(ui.NavigationPageUp, input.KeyGamepadLeftShoulder)
		keys.SetKeys(ui.NavigationPageDown, input.KeyGamepadRightShoulder)
	}
	n.Step()
	n.tap(n.slot, input.KeyGamepadRightShoulder)
	n.tap(n.slot, input.KeyGamepadRightShoulder)
	n.stepAndExpect(firstScrollRowID)
	n.expectListAt(200)
	n.tap(n.slot, input.KeyGamepadLeftShoulder)
	n.stepAndExpect(firstScrollRowID)
	n.expectListAt(100)
}

func TestMovingFocusGlidesTheElementIntoView(t *testing.T) {
	n := newListNavigator(t, &ui.Config{AlwaysShowFocus: true})
	for range 7 {
		n.tap(n.slot, input.KeyGamepadDpadDown)
	}
	n.stepAndExpect(firstScrollRowID + 7)
	n.expectListAt(0)
	stepGlide(n.Harness)
	n.expectListAt(60)
}

func TestASliderIsToldOfTheDirectionsItTakes(t *testing.T) {
	const sliderID gameID = 50
	var told []interaction
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeReadingPlugin(func(interactions interactions) {
		told = slices.Clone(interactions.All())
	}))
	n.Harness.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			declarePanel(tree, red, 10, 10).ID(sliderID).Focusable().AdjustableX(),
			declarePanel(tree, red, 10, 10).ID(sliderID+1).Focusable(),
		))
		tree.Focus(sliderID)
	})
	n.Step()
	n.Step()
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, -1)
	n.stepAndExpect(sliderID)

	adjust := interaction{ID: sliderID, Kind: ui.InteractionAdjust, Button: ui.ButtonNone, Rect: m.Rect{Width: 10, Height: 10}}
	right, left := adjust, adjust
	right.Direction = ui.NavigationRight
	left.Direction = ui.NavigationLeft
	if want := []interaction{right, left}; !slices.Equal(told, want) {
		t.Errorf("told of %+v, want %+v", told, want)
	}
}

func TestTheGameReadsWhetherFocusIsInUse(t *testing.T) {
	var inUse gameID
	var isInUse bool
	n := newNavigator(t, nil, makeReadingPlugin(func(interactions interactions) {
		inUse, isInUse = interactions.FocusInUse()
	}))
	n.Step()
	if isInUse {
		t.Errorf("focus is in use on %d at first", inUse)
	}
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)
	if !isInUse || inUse != 2 {
		t.Errorf("focus is in use on %d: %v, want on 2", inUse, isInUse)
	}
	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 200, Y: 200})
	n.Step()
	if isInUse {
		t.Errorf("focus is in use on %d once the pointer moved", inUse)
	}
}

func TestADialogThatOpensBringsWhatItFocusesIntoView(t *testing.T) {
	n := newNavigator(t, &ui.Config{InstantScroll: true})
	n.Harness.Declare(func(tree tree) {
		list := tree.Vertical().ID(scrollListID).ScrollY().MaxHeight(100).KeepFocusInside()
		for row := range gameID(20) {
			declared := declarePanel(tree, red, 20, 20).ID(firstScrollRowID + row).Focusable()
			if row == 9 {
				declared.FocusFirst()
			}
			list.Children(declared)
		}
		tree.Add(0, list)
	})
	n.Step()
	n.Step()

	n.expectListAt(100)
}
