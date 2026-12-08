package input_test

import (
	"fmt"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestKeysAndTextArriveInOrderAndTheStateHoldsLevels(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()

	mousePress := keyChange(window, input.KeyMouseLeft, true, input.ModifierShift)
	mousePress.Position = platform.Point{X: 10.5, Y: 20}
	h.fake.report(
		keyChange(window, input.KeyW, true, 0),
		input.Change{Kind: input.ChangeText, Window: window, Char: 'w'},
		keyChange(window, input.KeyW, true, 0),
		input.Change{Kind: input.ChangeText, Window: window, Char: 'w'},
		keyChange(window, input.KeyLeftShift, true, input.ModifierShift),
		input.Change{Kind: input.ChangeText, Window: window, Char: 'W'},
		keyChange(window, input.KeyW, false, input.ModifierShift),
		mousePress,
	)
	h.pump()

	h.expectPublished("the run",
		input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true},
		input.TextEvent{Window: window, Char: 'w'},
		input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Repeat: true},
		input.TextEvent{Window: window, Char: 'w'},
		input.KeyEvent{Window: window, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift},
		input.TextEvent{Window: window, Char: 'W'},
		input.KeyEvent{Window: window, Key: input.KeyW, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 10.5, Y: 20}},
	)
	h.expectHeld(map[input.Key]bool{
		input.KeyW:          false,
		input.KeyLeftShift:  true,
		input.KeyRightShift: false,
		input.KeyMouseLeft:  true,
	})
}

func TestEdgesHoldForTheLastRunOnly(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()

	h.fake.report(
		keyChange(window, input.KeyA, true, 0),
		keyChange(window, input.KeyS, true, 0),
		keyChange(window, input.KeyS, false, 0),
	)
	h.pump()
	h.expectEdges("the run of the presses", map[input.Key][2]bool{
		input.KeyA: {true, false},
		input.KeyS: {true, true},
		input.KeyD: {false, false},
	})

	h.fake.report(keyChange(window, input.KeyA, true, 0))
	h.pump()
	h.expectEdges("the run of a repeat", map[input.Key][2]bool{
		input.KeyA: {false, false},
		input.KeyS: {false, false},
	})

	h.fake.report(keyChange(window, input.KeyD, false, 0))
	h.fake.reportFocus(window, false)
	h.pump()
	h.expectEdges("the run of the focus loss", map[input.Key][2]bool{
		input.KeyA: {false, true},
		input.KeyD: {false, false},
	})

	h.pump()
	h.expectEdges("a run of nothing", map[input.Key][2]bool{
		input.KeyA: {false, false},
	})
}

// expectEdges checks JustPressed and JustReleased of each key against want.
func (h *harness) expectEdges(run string, want map[input.Key][2]bool) {
	h.t.Helper()
	for key, edges := range want {
		if got := [2]bool{h.state.JustPressed(key), h.state.JustReleased(key)}; got != edges {
			h.t.Errorf("after %s, %v just pressed and released are %v, want %v", run, key, got, edges)
		}
	}
}

func TestLosingFocusReleasesEveryHeldKeyAfterTheFocusEvent(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	modifiers := input.ModifierAlt | input.ModifierCapsLock

	h.fake.report(
		keyChange(window, input.KeyLeftAlt, true, modifiers),
		keyChange(window, input.KeyMouseRight, true, modifiers),
		keyChange(window, input.KeyTab, true, modifiers),
	)
	h.fake.reportFocus(window, false)
	h.pump()

	h.expectPublished("the focus loss",
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Key: input.KeyLeftAlt, Pressed: true, Modifiers: modifiers},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Modifiers: modifiers},
		input.KeyEvent{Window: window, Key: input.KeyTab, Pressed: true, Modifiers: modifiers},
		input.KeyEvent{Window: window, Key: input.KeyTab, MadeUp: true, Modifiers: input.ModifierCapsLock},
		input.KeyEvent{Window: window, Key: input.KeyLeftAlt, MadeUp: true, Modifiers: input.ModifierCapsLock},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, MadeUp: true, Modifiers: input.ModifierCapsLock},
	)
	h.expectHeld(map[input.Key]bool{input.KeyLeftAlt: false, input.KeyMouseRight: false, input.KeyTab: false})

	h.fake.report(keyChange(window, input.KeyTab, false, 0))
	h.pump()
	h.expectPublished("releasing a key the focus loss released")
}

func TestAReleaseInTheRunOfTheFocusLossIsMadeUpOnlyWhereItsSourceReportedNone(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	h.fake.report(
		keyChange(window, input.KeyA, true, 0),
		keyChange(window, input.KeyMouseLeft, true, 0),
		keyChange(window, input.KeyD, true, 0),
	)
	h.pump()
	h.takePublished()

	h.fake.report(keyChange(window, input.KeyA, false, 0), keyChange(window, input.KeyMouseLeft, false, 0))
	h.fake.reportFocus(window, false)
	h.fake.report(keyChange(window, input.KeyD, false, 0))
	h.pump()

	h.expectPublished("the releases and the focus loss",
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Key: input.KeyA},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft},
		input.KeyEvent{Window: window, Key: input.KeyD, MadeUp: true},
	)
}

func TestFocusChangesAreFoldedInOrderWithTheKeys(t *testing.T) {
	h := spawn(t, newFake())
	second := h.open()
	first := h.openFocused()

	h.fake.report(keyChange(first, input.KeyA, true, 0))
	h.fake.reportFocus(first, false)
	h.fake.reportFocus(second, true)
	h.fake.report(keyChange(second, input.KeyD, true, 0))
	h.pump()

	h.expectPublished("a key down on each side of the focus change",
		platform.FocusEvent{Window: first},
		platform.FocusEvent{Window: second, Focused: true},
		input.KeyEvent{Window: first, Key: input.KeyA, Pressed: true},
		input.KeyEvent{Window: first, Key: input.KeyA, MadeUp: true},
		input.KeyEvent{Window: second, Key: input.KeyD, Pressed: true},
	)
	h.expectHeld(map[input.Key]bool{input.KeyA: false, input.KeyD: true})
}

func TestAChangeNamingAWindowPlatformNoLongerKnowsIsDropped(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	closed := h.open()
	h.close(closed)
	h.takePublished()

	for _, unknown := range []platform.Window{closed, {}} {
		h.fake.report(
			keyChange(unknown, input.KeyW, true, 0),
			input.Change{Kind: input.ChangeText, Window: unknown, Char: 'w'},
			pointerChange(input.ChangePointerEnter, unknown, platform.Point{X: 1, Y: 2}),
			pointerChange(input.ChangePointerMove, unknown, platform.Point{X: 3, Y: 4}),
			input.Change{Kind: input.ChangeScroll, Window: unknown, ScrollDelta: platform.Point{Y: 1}},
			pointerChange(input.ChangePointerLeave, unknown, platform.Point{}),
			input.Change{Kind: input.ChangeFocus, Window: unknown, Focused: true},
		)
	}
	h.fake.report(keyChange(window, input.KeyA, true, 0))
	h.pump()

	h.expectPublished("changes of windows not known", input.KeyEvent{Window: window, Key: input.KeyA, Pressed: true})
	h.expectHeld(map[input.Key]bool{input.KeyW: false, input.KeyA: true})
	h.expectPointer(closed, platform.Point{}, false)
}

func TestAFocusLossOfAWindowPlatformNoLongerKnowsReleasesTheKeysHeld(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	closed := h.open()
	h.close(closed)
	h.fake.report(keyChange(window, input.KeyA, true, 0))
	h.pump()
	h.takePublished()

	h.fake.report(input.Change{Kind: input.ChangeFocus, Window: closed})
	h.pump()

	h.expectPublished("the focus loss", input.KeyEvent{Window: closed, Key: input.KeyA, MadeUp: true})
	h.expectHeld(map[input.Key]bool{input.KeyA: false})
}

func TestAFocusedWindowThatGoesAwayReleasesTheKeysHeld(t *testing.T) {
	for _, test := range []struct {
		name string
		// goAway has window go away in the run after it.
		goAway func(h *harness, window platform.Window)
	}{
		{"closed by the application", func(h *harness, window platform.Window) {
			h.edit = func(manager *platform.WindowManager, _ *input.HiddenPointers) { manager.Close(window) }
		}},
		{"closed by itself", func(h *harness, window platform.Window) {
			h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: window})
		}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, newFake())
			h.open()
			h.takePublished()
			window := h.openFocused()
			mousePress := keyChange(window, input.KeyMouseLeft, true, 0)
			mousePress.Position = platform.Point{X: 4, Y: 5}
			h.fake.report(
				pointerChange(input.ChangePointerEnter, window, platform.Point{X: 4, Y: 5}),
				keyChange(window, input.KeyA, true, input.ModifierShift|input.ModifierNumLock),
				mousePress,
				pointerChange(input.ChangePointerMove, window, platform.Point{X: 8, Y: 6}),
				keyChange(window, input.KeyLeftShift, true, input.ModifierShift|input.ModifierNumLock),
			)
			h.pump()
			h.takePublished()

			test.goAway(h, window)
			h.pump()

			h.expectPublished("the window going away",
				platform.WindowClosedEvent{Window: window},
				input.KeyEvent{Window: window, Key: input.KeyA, MadeUp: true, Modifiers: input.ModifierNumLock},
				input.KeyEvent{Window: window, Key: input.KeyLeftShift, MadeUp: true, Modifiers: input.ModifierNumLock},
				input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true, Modifiers: input.ModifierNumLock, Position: platform.Point{X: 8, Y: 6}},
			)
			h.expectHeld(map[input.Key]bool{input.KeyA: false, input.KeyLeftShift: false, input.KeyMouseLeft: false})
			h.expectEdges("the window going away", map[input.Key][2]bool{input.KeyA: {false, true}})
		})
	}
}

func TestAKeyPressedInTheRunTheFocusedWindowGoesAwayStaysHeld(t *testing.T) {
	h := spawn(t, newFake())
	next := h.open()
	h.takePublished()
	window := h.openFocused()
	h.fake.report(keyChange(window, input.KeyA, true, 0))
	h.pump()
	h.takePublished()

	h.fake.report(keyChange(window, input.KeyS, true, 0))
	h.fake.reportFocus(next, true)
	h.fake.report(keyChange(next, input.KeyD, true, 0))
	h.close(window)

	h.expectPublished("the close",
		platform.WindowClosedEvent{Window: window},
		platform.FocusEvent{Window: next, Focused: true},
		input.KeyEvent{Window: window, Key: input.KeyA, MadeUp: true},
		input.KeyEvent{Window: next, Key: input.KeyD, Pressed: true},
	)
	h.expectHeld(map[input.Key]bool{input.KeyA: false, input.KeyS: false, input.KeyD: true})
}

func TestAWindowWithoutTheFocusThatGoesAwayReleasesNothing(t *testing.T) {
	h := spawn(t, newFake())
	other := h.open()
	h.takePublished()
	window := h.openFocused()
	h.fake.report(keyChange(window, input.KeyA, true, 0))
	h.pump()
	h.takePublished()

	h.close(other)

	h.expectPublished("the close", platform.WindowClosedEvent{Window: other})
	h.expectHeld(map[input.Key]bool{input.KeyA: true})
}

func TestAChangeThatIsNoneOfItsSocketsPanics(t *testing.T) {
	for _, test := range []struct {
		name         string
		fromGamepads bool
		change       input.Change
		want         string
	}{
		{"no key", false, input.Change{Kind: input.ChangeKey, Key: 60000}, "Key(60000), which is no key"},
		{"a gamepad button from the keyboard", false, input.Change{Kind: input.ChangeKey, Key: input.KeyGamepadSouth}, "KeyGamepadSouth, which is no key of the keyboard or mouse"},
		{"a keyboard key from a gamepad", true, makeButtonChange(0, input.KeyA, true), "KeyA, which is no gamepad button"},
		{"OK from a gamepad", true, makeButtonChange(1, input.KeyGamepadOK, true), "KeyGamepadOK, which follows the button that means it"},
		{"cancel from a gamepad", true, makeButtonChange(1, input.KeyGamepadCancel, false), "KeyGamepadCancel, which follows the button that means it"},
		{"the keyboard's type", true, makeConnection(0, input.GamepadTypeKeyboard), "the keyboard gamepad's alone"},
		{"no axis", true, makeAxisChange(0, 6, 1), "axis 6"},
		{"no type", true, makeConnection(0, 100), "gamepad type 100"},
		{"a gamepad from the keyboard", false, makeConnection(0, input.GamepadTypeXbox), "not its socket's"},
		{"text from a gamepad", true, input.Change{Kind: input.ChangeText, Char: 'a'}, "not its socket's"},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, newFake())
			window := h.openFocused()

			h.fake.report(keyChange(window, input.KeyW, true, 0))
			h.fake.gamepads.report(makeConnection(1, input.GamepadTypeXbox))
			if test.fromGamepads {
				h.fake.gamepads.report(test.change)
			} else {
				h.fake.report(test.change)
			}
			h.pump()

			if logged := h.takeLogged(); len(logged) != 1 || !strings.Contains(logged[0].Error(), test.want) {
				t.Fatalf("the run logged %v, want its panic saying %q", logged, test.want)
			}
			h.expectPublished("the batch")
		})
	}
}

func TestAKernelWithoutAKeyboardMouseReadsNoInput(t *testing.T) {
	f := newFake()
	f.bindsKeyboardMouse = false
	f.layout = map[input.Key]rune{input.KeyQ: 'q'}
	h := spawn(t, f)
	window := h.open()
	h.expectPublished("the run", platform.WindowOpenedEvent{Window: window}, platform.FocusEvent{Window: window, Focused: true})
	h.expectLabels(map[input.Key]rune{input.KeyQ: 0})
	h.expectPointer(window, platform.Point{}, false)
}

func TestTwoKeyboardMiceBoundPanic(t *testing.T) {
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	defer func() {
		want := `plugin "second" binding input.KeyboardMouseSocket panicked: the socket is already bound, by "fake"`
		if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), want) {
			t.Fatalf("Spawn panicked with %v, want a panic saying %q", recovered, want)
		}
	}()
	supervisor.Spawn(nil, 1, newFake(), &secondKeyboardMouse{}, platform.NewPlugin(), input.NewPlugin())
}

// secondKeyboardMouse is a second plugin binding the KeyboardMouseSocket.
type secondKeyboardMouse struct{}

func (*secondKeyboardMouse) Name() kernel.PluginName { return "second" }

func (*secondKeyboardMouse) Dependencies() []kernel.PluginName { return nil }

func (*secondKeyboardMouse) Init(c *kernel.Configurator, _ any) error {
	c.BindSocket(kernel.Fill[input.KeyboardMouseSocket](newFake()))
	return nil
}

func (*secondKeyboardMouse) Start(*kernel.Kernel) error { return nil }

func (*secondKeyboardMouse) Stop(*kernel.Kernel) error { return nil }

func (*secondKeyboardMouse) Destroy() error { return nil }

// A steady run allocates nothing, with mcp's socket declared by a Caller and
// nothing called, as with no mcp listed, and once input_send's call is
// answered, with nothing queued.
func TestASteadyRunAllocatesNothing(t *testing.T) {
	for _, test := range []struct {
		name string
		// caller is the callerPlugin listed, if any, and sent whether a call to
		// input_send is answered before the runs measured.
		caller *callerPlugin
		sent   bool
	}{
		{"with no mcp", nil, false},
		{"with mcp listed and nothing called", &callerPlugin{}, false},
		{"with mcp listed and input_send answered", &callerPlugin{}, true},
	} {
		t.Run(test.name, func(t *testing.T) {
			var plugins []kernel.Plugin
			if test.caller != nil {
				plugins = append(plugins, test.caller)
			}
			h := spawn(t, newFake(), plugins...)
			first := h.openFocused()
			h.open()
			if test.sent {
				done := make(chan struct{})
				go func() {
					defer close(done)
					steps := []input.SendStep{{Kind: "key_down", Key: input.KeyW}, {Kind: "delay"}, {Kind: "key_up", Key: input.KeyW}}
					if _, err := test.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "send", input.SendRequest{Steps: steps}); err != nil {
						t.Errorf("input_send answered %v", err)
					}
				}()
				h.pumpUntil(done)
			}
			h.setHidden(first, true)
			h.fake.gamepads.report(makeConnection(0, input.GamepadTypeXbox), makeConnection(1, input.GamepadTypeXbox))
			h.pump()
			h.takePublished()
			var value float32
			count := 0
			run := func() {
				value = 1 - value
				h.fake.gamepads.report(makeAxisChange(0, input.GamepadAxisLeftX, value), makeAxisChange(1, input.GamepadAxisLeftX, value))
				h.pump()
				for gamepad := range h.state.Gamepads() {
					if h.state.IsGamepadConnected(gamepad) && !h.state.IsHeld(input.KeyGamepadSouth) && h.state.GamepadAxis(gamepad, input.GamepadAxisLeftX) == value {
						count++
					}
				}
			}
			run()
			count = 0
			if got := testing.AllocsPerRun(100, run); got != 0 {
				t.Errorf("a run of moved sticks, read, allocates %v times, want none", got)
			}
			if count != 2*101 {
				t.Errorf("the sticks read where they were moved %d times, want %d", count, 2*101)
			}
		})
	}
}
