package ui_test

import (
	"math"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/headless"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// navigator is a player with gamepads, in front of a row of focusable panels with IDs from
// 1 up.
type navigator struct {
	*uitest.Harness[gameID]
	t      *testing.T
	window platform.Window
	// slot is the first gamepad's.
	slot int
	// focusing are called with the harness's tree as the next update declares.
	focusing []func(tree tree)
}

// focusablePanelCount is how many panels a navigator's row has.
const focusablePanelCount = 12

// newNavigator answers a navigator whose first panel has the focus of the window, with a
// gamepad of gamepadType. uiConfig is ui's.
func newNavigator(t *testing.T, uiConfig *ui.Config, plugins ...kernel.Plugin) *navigator {
	t.Helper()
	n := &navigator{t: t, Harness: uitest.NewHarness[gameID](t)}
	n.Spawn(nil, nil, uiConfig, plugins...)
	n.window = n.OpenWindow(windowSize)
	n.slot = n.Gamepads().Connect(input.GamepadTypeXbox, "first")
	n.Harness.Declare(func(tree tree) {
		row := tree.Horizontal()
		for id := range gameID(focusablePanelCount) {
			row.Children(declarePanel(tree, red, 10, 10).ID(id+1).Focusable().
				StateParams(ui.VisualStateFlagFocused, ui.ColorParams{Color: green}))
		}
		tree.Add(0, row)
		for _, focus := range n.focusing {
			focus(tree)
		}
		n.focusing = nil
	})
	n.focus(1)
	n.Step()
	n.expectFocused(1)
	return n
}

// focus focuses id in the next update.
func (n *navigator) focus(id gameID) {
	n.focusing = append(n.focusing, func(tree tree) { tree.Focus(id) })
}

// tap presses button of the gamepad in slot and releases it, for the next update.
func (n *navigator) tap(slot int, button input.Key) {
	n.Gamepads().PressButton(slot, button)
	n.Gamepads().ReleaseButton(slot, button)
}

// expectFocused fails the test unless the panel with want has focus.
func (n *navigator) expectFocused(want gameID) {
	n.t.Helper()
	if got, ok := n.Focused(n.window); !ok || got != want {
		n.t.Errorf("%d has focus (there is one: %v), want %d", got, ok, want)
	}
}

// stepAndExpect steps, and fails the test unless the panel with want then has focus.
func (n *navigator) stepAndExpect(want gameID) {
	n.t.Helper()
	n.Step()
	n.expectFocused(want)
}

// findShown answers the IDs of the panels that look focused in the last frame.
func (n *navigator) findShown() []gameID {
	n.t.Helper()
	var shown []gameID
	for index, color := range frameColors(lastFrame(n.t, n.Harness)) {
		if color == green {
			shown = append(shown, gameID(index+1))
		}
	}
	return shown
}

// makeFocusKeysPlugin answers a plugin that does change to what navigates as each update
// reacts, change being nil where it does nothing.
func makeFocusKeysPlugin(change *func(keys ui.WriteFocusKeys)) kernel.Plugin {
	return testPlugin{name: "focus keys", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[ui.FocusKeys]) kernel.NoResult {
			if *change != nil {
				(*change)(ui.ElevateFocusKeys(handle))
				*change = nil
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

func TestTheDpadMovesFocusAndTheGameIsToldByTheUpdate(t *testing.T) {
	var told []interaction
	var focused, focusedOfZero gameID
	var hasFocus bool
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeReadingPlugin(func(interactions interactions) {
		told = slices.Clone(interactions.All())
		focused, hasFocus = interactions.Focused(platform.Window{})
		focusedOfZero = focused
	}))
	if len(told) != 0 || hasFocus {
		t.Errorf("as it asked for focus, the update was told of %+v, with focus on %d (%v)", told, focused, hasFocus)
	}
	n.Step()
	rect := func(id gameID) m.Rect { return m.Rect{X: 10 * float32(id-1), Width: 10, Height: 10} }
	focusIn := interaction{ID: 1, Kind: ui.InteractionFocusIn, Button: ui.ButtonNone, Rect: rect(1)}
	if !slices.Equal(told, []interaction{focusIn}) {
		t.Errorf("the next update was told of %+v, want %+v", told, focusIn)
	}

	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Step()

	want := []interaction{
		{ID: 1, Kind: ui.InteractionFocusOut, Button: ui.ButtonNone, Rect: rect(1)},
		{ID: 2, Kind: ui.InteractionFocusIn, Button: ui.ButtonNone, Rect: rect(2)},
	}
	if !slices.Equal(told, want) || focused != 2 || focusedOfZero != 2 || !hasFocus {
		t.Errorf("told of %+v with focus on %d (%v), want %+v", told, focused, hasFocus, want)
	}
	if shown := n.findShown(); !slices.Equal(shown, []gameID{2}) {
		t.Errorf("the frame of the move shows focus on %v", shown)
	}
}

// Each is pressed and released before the update.
func TestNoTapOfAGamepadIsLostOrOutOfOrder(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
	for _, button := range []input.Key{
		input.KeyGamepadDpadRight, input.KeyGamepadDpadRight, input.KeyGamepadDpadLeft, input.KeyGamepadDpadLeft,
		input.KeyGamepadDpadLeft, input.KeyGamepadDpadRight, input.KeyGamepadDpadRight, input.KeyGamepadDpadUp, input.KeyGamepadDpadDown,
	} {
		n.tap(n.slot, button)
	}

	n.stepAndExpect(3)
}

func TestWhileNothingIsFocusedTheButtonsAreTheGames(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true})
	n.focusing = append(n.focusing, func(tree tree) { tree.ClearFocus() })
	n.Step()

	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, 1)
	n.Step()

	if id, found := n.Focused(n.window); found {
		t.Errorf("%d has focus", id)
	}
	if told := lastInteractions(n.Harness); len(told) != 0 && told[0].Kind != ui.InteractionFocusOut {
		t.Errorf("told of %+v", told)
	}
	// A stick pushed meanwhile moves nothing until it is pushed anew.
	n.focus(1)
	for range 60 {
		n.Step()
	}
	n.expectFocused(1)
}

func TestAStickIsADirectionPastTheThresholdUntilItReturns(t *testing.T) {
	for _, test := range []struct {
		name      string
		threshold float32
		below     float32
	}{{"zero, for a half", 0, 0.5}, {"set", 0.8, 0.79}} {
		t.Run(test.name, func(t *testing.T) {
			n := newNavigator(t, &ui.Config{AlwaysShowFocus: true, StickThreshold: test.threshold})
			push := func(axis input.GamepadAxis, value float32) { n.Gamepads().MoveAxis(n.slot, axis, value) }
			push(input.GamepadAxisLeftX, test.below)
			n.stepAndExpect(1)
			push(input.GamepadAxisLeftX, 0.85)
			n.stepAndExpect(2)
			push(input.GamepadAxisLeftX, 1)
			n.stepAndExpect(2)
			push(input.GamepadAxisLeftX, test.below)
			n.stepAndExpect(2)
			push(input.GamepadAxisLeftX, 0.85)
			n.stepAndExpect(3)
			push(input.GamepadAxisLeftX, -0.85)
			n.stepAndExpect(2)
			push(input.GamepadAxisLeftX, 0)
			push(input.GamepadAxisRightX, 1)
			n.stepAndExpect(2)
		})
	}
}

func TestAHeldDirectionRepeatsByTheConfig(t *testing.T) {
	for _, test := range []struct {
		name            string
		config          ui.Config
		delay, interval int
	}{
		// An update is a 60th of a second.
		{"zero, for 400 ms and 100 ms", ui.Config{}, 24, 6},
		{"set", ui.Config{FocusRepeatDelay: 100 * time.Millisecond, FocusRepeatInterval: 50 * time.Millisecond}, 6, 3},
	} {
		for name, press := range map[string]func(n *navigator, isPressed bool){
			"d-pad": func(n *navigator, isPressed bool) {
				if isPressed {
					n.Gamepads().PressButton(n.slot, input.KeyGamepadDpadRight)
				} else {
					n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadDpadRight)
				}
			},
			"stick": func(n *navigator, isPressed bool) {
				value := float32(0)
				if isPressed {
					value = 1
				}
				n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, value)
			},
		} {
			t.Run(test.name+", "+name, func(t *testing.T) {
				config := test.config
				config.AlwaysShowFocus = true
				n := newNavigator(t, &config)
				press(n, true)
				n.stepAndExpect(2)
				// A step of a 60th is a little short of it, so it may take one more.
				wait := func(stepCount int, before, after gameID) {
					t.Helper()
					for range stepCount - 1 {
						n.stepAndExpect(before)
					}
					n.Step()
					if focused, _ := n.Focused(n.window); focused == before {
						n.Step()
					}
					n.expectFocused(after)
				}
				wait(test.delay, 2, 3)
				wait(test.interval-1, 3, 4)
				press(n, false)
				for range 2 * test.delay {
					n.stepAndExpect(4)
				}
			})
		}
	}
}

// The d-pad and the stick, or two gamepads: letting go of one leaves the other held.
func TestADirectionIsHeldUntilNothingPressesIt(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true, FocusRepeatDelay: time.Second / 10})
	second := n.Gamepads().Connect(input.GamepadTypeSwitch, "second")
	// Another direction held, which moves nothing, keeps none of them held.
	n.Gamepads().PressButton(n.slot, input.KeyGamepadDpadUp)
	n.Gamepads().PressButton(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)
	n.Gamepads().PressButton(second, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(second, input.GamepadAxisLeftX, 1)
	n.stepAndExpect(4)
	n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(second, input.GamepadAxisLeftX, 0)
	for range 10 {
		n.Step()
	}
	n.expectFocused(5)

	// One that disconnects lets go.
	n.Gamepads().Disconnect(second)
	for range 60 {
		n.Step()
	}
	n.expectFocused(5)
}

func TestAKeyboardPlaysAsAGamepad(t *testing.T) {
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, testPlugin{name: "mapping", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[input.KeyboardGamepad]) kernel.NoResult {
			input.ElevateKeyboardGamepad(handle).MapButton(input.KeyRight, input.KeyGamepadDpadRight)
			input.ElevateKeyboardGamepad(handle).MapStick(input.KeyA, input.LeftStickLeft)
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}})
	n.Step()

	n.KeyboardMouse().PressKey(n.window, input.KeyRight)
	n.KeyboardMouse().ReleaseKey(n.window, input.KeyRight)
	n.KeyboardMouse().PressKey(n.window, input.KeyRight)
	n.stepAndExpect(3)
	// Held, it repeats as a gamepad's does.
	for range 26 {
		n.Step()
	}
	n.expectFocused(4)
	n.KeyboardMouse().ReleaseKey(n.window, input.KeyRight)
	n.KeyboardMouse().PressKey(n.window, input.KeyA)
	n.stepAndExpect(3)
}

func TestTheGameBindsKeysAndAKeyOfTheKeyboardRepeatsAsTheSystemHasIt(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeFocusKeysPlugin(&change))
	change = func(keys ui.WriteFocusKeys) {
		if got := slices.Collect(keys.Keys(ui.NavigationRight)); !slices.Equal(got, []input.Key{input.KeyGamepadDpadRight}) || keys.MoveStick() != ui.StickLeft || keys.Gamepad() != (input.Gamepad{}) {
			t.Errorf("right is bound to %v unless the game binds it", got)
		}
		if got := slices.Collect(keys.Keys(ui.NavigationNext)); len(got) != 0 {
			t.Errorf("next is bound to %v unless the game binds it", got)
		}
		keys.SetKeys(ui.NavigationRight)
		keys.SetKeys(ui.NavigationNext, input.KeyTab, input.KeyGamepadRightShoulder, input.KeyTab)
		keys.SetKeys(ui.NavigationPrevious, input.KeyGamepadLeftShoulder)
		keys.SetMoveStick(ui.StickRight)
		if got := slices.Collect(keys.Keys(ui.NavigationNext)); !slices.Equal(got, []input.Key{input.KeyTab, input.KeyGamepadRightShoulder}) {
			t.Errorf("next is bound to %v", got)
		}
	}
	n.Step()

	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, 1)
	n.stepAndExpect(1)
	n.tap(n.slot, input.KeyGamepadRightShoulder)
	n.stepAndExpect(2)
	n.tap(n.slot, input.KeyGamepadLeftShoulder)
	n.tap(n.slot, input.KeyGamepadLeftShoulder)
	n.stepAndExpect(focusablePanelCount)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightX, -1)
	n.stepAndExpect(focusablePanelCount - 1)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightX, 0)
	n.Step()

	// Held, a key repeats by the system's presses alone, three of them.
	n.KeyboardMouse().PressKey(n.window, input.KeyTab)
	n.stepAndExpect(focusablePanelCount)
	for range 60 {
		n.Step()
	}
	n.KeyboardMouse().PressKey(n.window, input.KeyTab)
	n.KeyboardMouse().PressKey(n.window, input.KeyTab)
	n.KeyboardMouse().PressKey(n.window, input.KeyTab)
	n.stepAndExpect(3)

	change = func(keys ui.WriteFocusKeys) { keys.SetMoveStick(ui.StickNone) }
	n.Step()
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisRightX, 1)
	n.stepAndExpect(3)
}

// What is held as its binding goes is held until it is let go of.
func TestADirectionHeldIsLetGoOfByItsKeyWhateverItIsBoundToByThen(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true, FocusRepeatDelay: time.Second / 10}, makeFocusKeysPlugin(&change))
	n.Gamepads().PressButton(n.slot, input.KeyGamepadDpadRight)
	change = func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationRight) }
	n.stepAndExpect(2)
	for range 8 {
		n.Step()
	}
	n.expectFocused(3)
	n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadDpadRight)
	for range 60 {
		n.Step()
	}
	n.expectFocused(3)
}

func TestOneGamepadAloneDrivesUIWhereTheGameNamesOne(t *testing.T) {
	var change func(keys ui.WriteFocusKeys)
	var connected []input.Gamepad
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, makeFocusKeysPlugin(&change), testPlugin{name: "gamepads", init: func(configurator *kernel.Configurator) {
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event input.GamepadConnectedEvent) (input.GamepadConnectedEvent, kernel.JobHandle) {
			connected = append(connected, event.Gamepad)
			return event, in
		})
	}})
	second := n.Gamepads().Connect(input.GamepadTypeSwitch, "second")
	n.tap(second, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)

	change = func(keys ui.WriteFocusKeys) {
		keys.SetGamepad(connected[1])
		keys.SetKeys(ui.NavigationNext, input.KeyTab)
	}
	n.Step()
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, 1)
	n.stepAndExpect(2)
	n.tap(second, input.KeyGamepadDpadRight)
	n.Gamepads().MoveAxis(second, input.GamepadAxisLeftX, 1)
	n.stepAndExpect(4)
	// A key of the keyboard is no gamepad's.
	n.KeyboardMouse().PressKey(n.window, input.KeyTab)
	n.stepAndExpect(5)
}

func TestBindingWhatCannotBeBoundPanics(t *testing.T) {
	for name, bind := range map[string]func(keys ui.WriteFocusKeys){
		"no action":       func(keys ui.WriteFocusKeys) { keys.SetKeys(0, input.KeyTab) },
		"an action past":  func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationPageDown+1, input.KeyTab) },
		"no key":          func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationNext, input.KeyUnknown) },
		"a mouse button":  func(keys ui.WriteFocusKeys) { keys.SetKeys(ui.NavigationNext, input.KeyMouse4) },
		"no such a stick": func(keys ui.WriteFocusKeys) { keys.SetMoveStick(ui.StickRight + 1) },
		"none to scroll":  func(keys ui.WriteFocusKeys) { keys.SetScrollStick(ui.StickRight + 1) },
	} {
		t.Run(name, func(t *testing.T) {
			panicked := false
			change := func(keys ui.WriteFocusKeys) {
				defer func() { panicked = recover() != nil }()
				bind(keys)
			}
			newNavigator(t, nil, makeFocusKeysPlugin(&change))
			if !panicked {
				t.Error("it did not panic")
			}
		})
	}
}

func TestAConfigOfFocusThatCannotBePanics(t *testing.T) {
	expectConfigPanics(t, map[string]ui.Config{
		"a delay below zero":      {FocusRepeatDelay: -1},
		"an interval below zero":  {FocusRepeatInterval: -1},
		"a threshold below zero":  {StickThreshold: -0.1},
		"a threshold above 1":     {StickThreshold: 1.1},
		"a threshold that is NaN": {StickThreshold: float32(math.NaN())},
		"a speed below zero":      {StickScrollSpeed: -1},
		"an infinite speed":       {StickScrollSpeed: float32(math.Inf(1))},
		"a speed that is NaN":     {StickScrollSpeed: float32(math.NaN())},
	})
}

func TestTheFocusedLookHidesWhileThePointerIsInUseAndTheNextPressOnlyShowsIt(t *testing.T) {
	n := newNavigator(t, nil)
	expectShown := func(want ...gameID) {
		t.Helper()
		if shown := n.findShown(); !slices.Equal(shown, want) {
			t.Errorf("focus shows on %v, want %v", shown, want)
		}
	}
	expectShown()
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(1)
	expectShown(1)
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)
	expectShown(2)

	n.KeyboardMouse().MovePointer(n.window, platform.Point{X: 200, Y: 200})
	n.stepAndExpect(2)
	expectShown()
	n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, -1)
	n.stepAndExpect(2)
	expectShown(2)
	// Where it stays, it is not in use.
	n.stepAndExpect(2)
	expectShown(2)

	n.focus(4)
	n.stepAndExpect(4)
	expectShown(4)
}

// makeTwoWindows answers a harness of two windows, and them, each showing two focusable
// panels with the same IDs, whose trees do what asked says, the second window's after the
// first's.
func makeTwoWindows(t *testing.T, asked *[2]func(tree tree), plugins ...kernel.Plugin) (*uitest.Harness[gameID], [2]platform.Window) {
	var windows [2]platform.Window
	var declares []func(tree tree)
	for index := range windows {
		declares = append(declares, func(tree tree) {
			tree.SetCamera(canvas.Camera{Window: windows[index], Pivot: topLeft, Layers: canvas.MakeLayer(int32(index))})
			tree.Add(int32(index), tree.Horizontal(
				declarePanel(tree, red, 10, 10).ID(1).Focusable(), declarePanel(tree, red, 10, 10).ID(2).Focusable(),
				declarePanel(tree, red, 10, 10).ID(gameID(10+index)).Focusable(),
			))
			if ask := asked[index]; ask != nil {
				ask(tree)
				asked[index] = nil
			}
		})
	}
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true}, append(plugins, makeDeclaringPlugin(declares...))...)
	for index := range windows {
		windows[index] = h.OpenWindow(windowSize)
	}
	h.Step()
	return h, windows
}

func TestFocusAndClearFocusActOnTheWindowTheTreeIsSeenIn(t *testing.T) {
	var asked [2]func(tree tree)
	h, windows := makeTwoWindows(t, &asked)
	expect := func(want ...m.Maybe[gameID]) {
		t.Helper()
		h.Step()
		for index, window := range windows {
			if id, ok := h.Focused(window); ok != want[index].Present() || id != want[index].Or(0) {
				t.Errorf("window %d's focus is on %d (%v), want %v", index, id, ok, want[index])
			}
		}
	}
	none := m.Maybe[gameID]{}

	asked[1] = func(tree tree) { tree.Focus(2) }
	expect(none, m.Some[gameID](2))
	asked[0] = func(tree tree) { tree.Focus(1) }
	expect(m.Some[gameID](1), m.Some[gameID](2))
	// What is in the other window alone takes that one's.
	asked[0] = func(tree tree) { tree.Focus(11) }
	expect(m.Some[gameID](1), m.Some[gameID](11))
	asked[0] = func(tree tree) { tree.ClearFocus() }
	expect(none, m.Some[gameID](11))
	// Each tree's calls are met in turn, and a later tree's after them.
	asked[0] = func(tree tree) { tree.Focus(11); tree.Focus(1); tree.Focus(10) }
	asked[1] = func(tree tree) { tree.ClearFocus() }
	expect(m.Some[gameID](10), none)
}

// As while its window has not opened yet, or has closed.
func TestATreeWhoseWindowIsNotOpenTakesNoFocus(t *testing.T) {
	var asked [2]func(tree tree)
	var windows [2]platform.Window
	isClosing := false
	h, windows := makeTwoWindows(t, &asked, makeManagerPlugin(func(manager *platform.WindowManager) {
		if isClosing {
			manager.Close(windows[1])
		}
	}))
	isClosing = true
	h.Step()
	h.Step()
	isClosing = false
	asked[1] = func(tree tree) { tree.Focus(11) }

	h.Step()

	if id, found := h.Focused(windows[1]); found {
		t.Errorf("%d has the focus of a window that closed", id)
	}
}

// Two windows have a focus each, and the buttons go to the one with the keyboard focus.
func TestNavigationMovesTheFocusOfTheFocusedWindow(t *testing.T) {
	var asked [2]func(tree tree)
	h, windows := makeTwoWindows(t, &asked)
	slot := h.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	asked[0] = func(tree tree) { tree.Focus(1) }
	asked[1] = func(tree tree) { tree.Focus(1) }
	h.Step()

	// The one opened last has the keyboard focus.
	h.Gamepads().PressButton(slot, input.KeyGamepadDpadRight)
	h.Gamepads().ReleaseButton(slot, input.KeyGamepadDpadRight)
	h.Step()

	first, _ := h.Focused(windows[0])
	second, _ := h.Focused(windows[1])
	if first != 1 || second != 2 {
		t.Errorf("focus is on %d and %d, want 1 and 2", first, second)
	}
}

// headlessWindows is a plugin that hands the test the windows of the run.
func headlessWindows(windows **headless.Windows) kernel.Plugin {
	return testPlugin{name: "windows", init: func(configurator *kernel.Configurator) {
		configurator.OverrideSocket(func(socket platform.WindowsSocket, _, _ bool) platform.WindowsSocket {
			*windows = socket.(*headless.Windows)
			return socket
		})
	}}
}

// A button held as the keyboard focus leaves its window is let go of there, and presses
// nothing in the window it went to until it is pressed anew, whether a d-pad or a stick.
func TestWhatIsHeldIsLetGoOfAsItsWindowLosesTheKeyboardFocus(t *testing.T) {
	var windows *headless.Windows
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true, FocusRepeatDelay: time.Second / 10}, headlessWindows(&windows))
	for _, pushed := range []struct {
		press, release func()
	}{
		{func() { n.Gamepads().PressButton(n.slot, input.KeyGamepadDpadRight) }, func() { n.Gamepads().ReleaseButton(n.slot, input.KeyGamepadDpadRight) }},
		{func() { n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, 1) }, func() { n.Gamepads().MoveAxis(n.slot, input.GamepadAxisLeftX, 0) }},
	} {
		n.focus(1)
		n.Step()
		pushed.press()
		n.stepAndExpect(2)
		other := n.OpenWindow(windowSize)
		for range 30 {
			n.Step()
		}
		n.expectFocused(2)
		windows.SetFocused(n.window, true)
		for range 30 {
			n.Step()
		}
		n.expectFocused(2)
		pushed.release()
		n.Step()
		pushed.press()
		n.stepAndExpect(3)
		pushed.release()
		n.Step()
		windows.SetFocused(other, false)
	}
}

func TestAnElementKeepsFocusWhileItsWindowShowsNothing(t *testing.T) {
	var windows *headless.Windows
	n := newNavigator(t, &ui.Config{AlwaysShowFocus: true}, headlessWindows(&windows))
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(2)
	n.Step()

	windows.Resize(n.window, platform.Size{}, platform.Size{}, 1)
	n.stepAndExpect(2)
	n.stepAndExpect(2)
	if told := lastInteractions(n.Harness); len(told) != 0 {
		t.Errorf("told of %+v", told)
	}
	windows.Resize(n.window, windowSize, windowSize, 1)
	n.Step()
	n.tap(n.slot, input.KeyGamepadDpadRight)
	n.stepAndExpect(3)
}

func TestAWindowThatClosesLosesItsFocus(t *testing.T) {
	isClosing := false
	var n *navigator
	n = newNavigator(t, nil, makeManagerPlugin(func(manager *platform.WindowManager) {
		if isClosing {
			manager.Close(n.window)
		}
	}))
	n.Step()
	other := n.OpenWindow(windowSize)
	isClosing = true

	n.Step()
	isClosing = false
	n.Step()
	n.Step()

	var kinds []ui.InteractionKind
	for _, told := range n.Interactions() {
		for _, interaction := range told {
			kinds = append(kinds, interaction.Kind)
		}
	}
	if !slices.Equal(kinds, []ui.InteractionKind{ui.InteractionFocusIn, ui.InteractionFocusOut}) {
		t.Errorf("told of %v, want focus coming and going", kinds)
	}
	for _, window := range []platform.Window{n.window, other} {
		if id, found := n.Focused(window); found {
			t.Errorf("%d has a focus", id)
		}
	}
}

func TestFocusOnATreeOfATextureIsReportedOnceAndNotTaken(t *testing.T) {
	for name, ask := range map[string]func(tree tree){
		"focused":                 func(tree tree) { tree.Focus(1) },
		"cleared":                 func(tree tree) { tree.ClearFocus() },
		"focused by another tree": nil,
	} {
		t.Run(name, func(t *testing.T) {
			var texture render.Texture
			h, window := newWindowHarness(t, makeTextureMaker(&texture), makeDeclaringPlugin(func(tree tree) {
				if ask == nil {
					tree.Focus(1)
				}
			}))
			h.ExpectReport(ui.ReportKindFocusOnTexture)
			h.Declare(func(tree tree) {
				if texture == (render.Texture{}) {
					return
				}
				tree.SetCamera(canvas.Camera{Texture: texture, Pivot: topLeft})
				tree.Add(0, declarePanel(tree, red, 64, 32).ID(1).Focusable())
				if ask != nil {
					ask(tree)
				}
			})

			for range 4 {
				h.Step()
			}

			if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindFocusOnTexture {
				t.Errorf("reported %v, want the one mistake, once", reports)
			}
			if id, found := h.Focused(window); found {
				t.Errorf("%d has focus", id)
			}
		})
	}
}

// An element with the ID in a window too takes focus, and nothing is reported.
func TestFocusOnAnElementInAWindowAndOnATextureIsTheWindows(t *testing.T) {
	var texture render.Texture
	h, window := newWindowHarness(t, makeTextureMaker(&texture), makeDeclaringPlugin(func(tree tree) {
		tree.Add(0, declarePanel(tree, red, 10, 10).ID(1).Focusable())
	}))
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Texture: texture, Pivot: topLeft, Layers: canvas.MakeLayer(50)})
		tree.Add(50, declarePanel(tree, red, 64, 32).ID(1).Focusable())
		tree.Focus(1)
	})

	h.Step()
	h.Step()

	if id, found := h.Focused(window); !found || id != 1 {
		t.Errorf("%d has focus (there is one: %v), want the window's element", id, found)
	}
}

// From the first of four panels, two by two: right, down, left and up again.
func TestTheDpadAndTheStickMoveFocusTheWayTheyArePushed(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, &ui.Config{AlwaysShowFocus: true})
	window := h.OpenWindow(windowSize)
	slot := h.Gamepads().Connect(input.GamepadTypeXbox, "gamepad")
	isAsking := true
	h.Declare(func(tree tree) {
		grid := tree.Grid().Columns(2)
		for id := range gameID(4) {
			grid.Children(declarePanel(tree, red, 10, 10).ID(id + 1).Focusable())
		}
		tree.Add(0, grid)
		if isAsking {
			tree.Focus(1)
		}
	})
	h.Step()
	isAsking = false
	rounds := map[string][]func(){}
	for _, pushed := range []struct {
		button input.Key
		axis   input.GamepadAxis
		value  float32
	}{
		{input.KeyGamepadDpadRight, input.GamepadAxisLeftX, 1},
		{input.KeyGamepadDpadDown, input.GamepadAxisLeftY, 1},
		{input.KeyGamepadDpadLeft, input.GamepadAxisLeftX, -1},
		{input.KeyGamepadDpadUp, input.GamepadAxisLeftY, -1},
	} {
		rounds["d-pad"] = append(rounds["d-pad"], func() {
			h.Gamepads().PressButton(slot, pushed.button)
			h.Gamepads().ReleaseButton(slot, pushed.button)
			h.Step()
		})
		rounds["stick"] = append(rounds["stick"], func() {
			h.Gamepads().MoveAxis(slot, pushed.axis, pushed.value)
			h.Step()
			h.Gamepads().MoveAxis(slot, pushed.axis, 0)
			h.Step()
		})
	}
	for name, round := range rounds {
		var got []gameID
		for _, push := range round {
			push()
			focused, _ := h.Focused(window)
			got = append(got, focused)
		}
		if !slices.Equal(got, []gameID{2, 4, 3, 1}) {
			t.Errorf("the %s moves focus to %v", name, got)
		}
	}
}
