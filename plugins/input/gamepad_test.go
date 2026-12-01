package input_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// connect connects a gamepad of gamepadType, named name, in slot, checks its
// event, and answers it.
func (h *harness) connect(slot int, gamepadType input.GamepadType, name string) input.Gamepad {
	h.t.Helper()
	h.fake.gamepads.names[slot] = name
	h.fake.gamepads.report(makeConnection(slot, gamepadType))
	h.pump()
	published := h.takePublished()
	if len(published) == 1 {
		if event, ok := published[0].(input.GamepadConnectedEvent); ok && event.Type == gamepadType && event.Gamepad != (input.Gamepad{}) {
			return event.Gamepad
		}
	}
	h.t.Fatalf("connecting published %v, want one GamepadConnectedEvent of type %d", published, gamepadType)
	return input.Gamepad{}
}

// expectGamepads checks the gamepads connected against want.
func (h *harness) expectGamepads(want ...input.Gamepad) {
	h.t.Helper()
	if got := slices.Collect(h.state.Gamepads()); !slices.Equal(got, want) {
		h.t.Errorf("the gamepads are %v, want %v", got, want)
	}
	if got := h.state.IsGamepadConnected(input.Gamepad{}); got != (len(want) > 0) {
		h.t.Errorf("a gamepad is connected is %v, want %v", got, len(want) > 0)
	}
}

// expectButton checks whether gamepad holds button, and whether it was just
// pressed and released.
func (h *harness) expectButton(gamepad input.Gamepad, button input.Key, held, pressed, released bool) {
	h.t.Helper()
	got := [3]bool{h.state.IsGamepadHeld(gamepad, button), h.state.GamepadJustPressed(gamepad, button), h.state.GamepadJustReleased(gamepad, button)}
	if want := [3]bool{held, pressed, released}; got != want {
		h.t.Errorf("%v of %v is held, just pressed and just released %v, want %v", button, gamepad, got, want)
	}
}

// expectAxis checks where axis of gamepad is.
func (h *harness) expectAxis(gamepad input.Gamepad, axis input.GamepadAxis, want float32) {
	h.t.Helper()
	if got := h.state.GamepadAxis(gamepad, axis); got != want {
		h.t.Errorf("axis %d of %v is at %v, want %v", axis, gamepad, got, want)
	}
}

func TestAGamepadIsConnectedWithItsTypeAndName(t *testing.T) {
	h := spawn(t, newFake())
	h.openFocused()
	h.expectGamepads()

	first := h.connect(3, input.GamepadTypeSwitch, "Pro Controller")
	second := h.connect(0, input.GamepadTypeXbox, "Xbox Controller")

	h.expectGamepads(first, second)
	for _, test := range []struct {
		gamepad     input.Gamepad
		name        string
		gamepadType input.GamepadType
	}{
		{first, "Pro Controller", input.GamepadTypeSwitch},
		{second, "Xbox Controller", input.GamepadTypeXbox},
		{input.Gamepad{}, "", input.GamepadTypeUnknown},
	} {
		if !h.state.IsGamepadConnected(test.gamepad) {
			t.Errorf("%v is not connected", test.gamepad)
		}
		if got := h.state.GamepadName(test.gamepad); got != test.name {
			t.Errorf("%v is named %q, want %q", test.gamepad, got, test.name)
		}
		if got := h.state.GamepadType(test.gamepad); got != test.gamepadType {
			t.Errorf("%v is of type %d, want %d", test.gamepad, got, test.gamepadType)
		}
	}
}

func TestAGamepadHandleIsNeverReused(t *testing.T) {
	h := spawn(t, newFake())
	h.openFocused()
	first := h.connect(0, input.GamepadTypeXbox, "first")
	seen := []input.Gamepad{first}
	for range 3 {
		h.fake.gamepads.report(makeDisconnection(0))
		h.pump()
		h.expectPublished("the disconnection", input.GamepadDisconnectedEvent{Gamepad: seen[len(seen)-1]})
		h.expectGamepads()
		again := h.connect(0, input.GamepadTypeXbox, "again")
		if slices.Contains(seen, again) {
			t.Fatalf("%v names a connection before it too", again)
		}
		seen = append(seen, again)
	}

	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadLeftShoulder, true), makeAxisChange(0, input.GamepadAxisLeftX, 1))
	h.pump()
	if h.state.IsGamepadConnected(first) || h.state.GamepadName(first) != "" || h.state.GamepadType(first) != input.GamepadTypeUnknown {
		t.Error("the first handle still names a gamepad")
	}
	h.expectButton(first, input.KeyGamepadLeftShoulder, false, false, false)
	h.expectAxis(first, input.GamepadAxisLeftX, 0)
}

func TestADisconnectionReleasesTheButtonsHeldFirst(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	other := h.connect(1, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(
		makeButtonChange(0, input.KeyGamepadGuide, true),
		makeButtonChange(0, input.KeyGamepadLeftShoulder, true),
		makeButtonChange(1, input.KeyGamepadRightShoulder, true),
		makeAxisChange(0, input.GamepadAxisRightY, -0.5),
		makeAxisChange(1, input.GamepadAxisRightY, 0.25),
	)
	h.pump()
	h.takePublished()
	h.expectAxis(input.Gamepad{}, input.GamepadAxisRightY, -0.5)

	h.fake.gamepads.report(makeDisconnection(0))
	h.pump()

	h.expectPublished("the disconnection",
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, MadeUp: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadGuide, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: gamepad},
	)
	h.expectGamepads(other)
	h.expectButton(gamepad, input.KeyGamepadLeftShoulder, false, false, true)
	h.expectButton(input.Gamepad{}, input.KeyGamepadLeftShoulder, false, false, true)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: false, input.KeyGamepadGuide: false, input.KeyGamepadRightShoulder: true})
	h.expectEdges("the disconnection", map[input.Key][2]bool{input.KeyGamepadLeftShoulder: {false, true}, input.KeyGamepadRightShoulder: {false, false}})
	h.expectAxis(gamepad, input.GamepadAxisRightY, 0)
	h.expectAxis(input.Gamepad{}, input.GamepadAxisRightY, 0.25)

	h.pump()
	h.expectPublished("a run of nothing")
	h.expectButton(gamepad, input.KeyGamepadLeftShoulder, false, false, false)
	h.expectEdges("a run of nothing", map[input.Key][2]bool{input.KeyGamepadLeftShoulder: {false, false}})
}

func TestAnotherGamepadInTheSlotIsADisconnectionAndAConnection(t *testing.T) {
	for _, test := range []struct {
		name    string
		changes []input.Change
	}{
		{"both reported", []input.Change{makeDisconnection(0), makeConnection(0, input.GamepadTypePlayStation)}},
		{"the connection alone reported", []input.Change{makeConnection(0, input.GamepadTypePlayStation)}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, newFake())
			window := h.openFocused()
			before := h.connect(0, input.GamepadTypeXbox, "before")
			h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadNorth, true), makeAxisChange(0, input.GamepadAxisLeftTrigger, 1))
			h.pump()
			h.takePublished()

			h.fake.gamepads.names[0] = "after"
			h.fake.gamepads.report(test.changes...)
			h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadNorth, true))
			h.pump()

			after := slices.Collect(h.state.Gamepads())
			if len(after) != 1 || after[0] == before {
				t.Fatalf("the gamepads are %v, want a new one alone", after)
			}
			h.expectPublished("the replacement",
				input.KeyEvent{Window: window, Gamepad: before, Key: input.KeyGamepadNorth, MadeUp: true},
				input.GamepadDisconnectedEvent{Gamepad: before},
				input.GamepadConnectedEvent{Gamepad: after[0], Type: input.GamepadTypePlayStation},
				input.KeyEvent{Window: window, Gamepad: after[0], Key: input.KeyGamepadNorth, Pressed: true},
			)
			if got := h.state.GamepadName(after[0]); got != "after" {
				t.Errorf("the gamepad is named %q, want %q", got, "after")
			}
			h.expectButton(before, input.KeyGamepadNorth, false, false, true)
			h.expectButton(after[0], input.KeyGamepadNorth, true, true, false)
			h.expectAxis(after[0], input.GamepadAxisLeftTrigger, 0)
		})
	}
}

func TestAChangeOfASlotWithNoGamepadIsDropped(t *testing.T) {
	h := spawn(t, newFake())
	h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")

	h.fake.gamepads.report(
		makeButtonChange(1, input.KeyGamepadLeftShoulder, true),
		makeAxisChange(1, input.GamepadAxisLeftX, 1),
		makeDisconnection(1),
		makeDisconnection(-1),
	)
	h.pump()

	h.expectPublished("the changes")
	h.expectGamepads(gamepad)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: false})
	h.expectAxis(input.Gamepad{}, input.GamepadAxisLeftX, 0)
}

func TestAButtonIsAKeyWithItsGamepad(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")

	h.fake.report(keyChange(window, input.KeyLeftShift, true, input.ModifierShift))
	press := makeButtonChange(0, input.KeyGamepadLeftShoulder, true)
	press.Modifiers = input.ModifierShift
	press.Position = platform.Point{X: 1, Y: 1}
	h.fake.gamepads.report(
		press,
		press,
		makeButtonChange(0, input.KeyGamepadRightShoulder, true),
		makeButtonChange(0, input.KeyGamepadRightShoulder, false),
		makeButtonChange(0, input.KeyGamepadRightShoulder, false),
	)
	h.pump()

	h.expectPublished("the buttons, after the keyboard's keys",
		input.KeyEvent{Window: window, Key: input.KeyLeftShift, Pressed: true, Modifiers: input.ModifierShift},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadRightShoulder, Pressed: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadRightShoulder},
	)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: true, input.KeyGamepadRightShoulder: false})
	h.expectEdges("the run", map[input.Key][2]bool{input.KeyGamepadLeftShoulder: {true, false}, input.KeyGamepadRightShoulder: {true, true}})
	h.expectButton(gamepad, input.KeyLeftShift, false, false, false)
	h.expectButton(input.Gamepad{}, input.KeyLeftShift, false, false, false)
}

func TestGamepadButtonsAreToldFromMouseButtonsAndKeyboardKeys(t *testing.T) {
	for key, want := range map[input.Key][2]bool{
		input.KeyContextMenu:   {false, false},
		input.KeyMouse5:        {true, false},
		input.KeyGamepadSouth:  {false, true},
		input.KeyGamepadGuide:  {false, true},
		input.KeyGamepadOK:     {false, true},
		input.KeyGamepadCancel: {false, true},
	} {
		if got := [2]bool{key.IsMouseButton(), key.IsGamepadButton()}; got != want {
			t.Errorf("%v is a mouse and a gamepad button %v, want %v", key, got, want)
		}
	}
}

func TestStateAnswersForOneGamepadOrAny(t *testing.T) {
	h := spawn(t, newFake())
	h.openFocused()
	first := h.connect(0, input.GamepadTypeXbox, "")
	second := h.connect(1, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(
		makeButtonChange(0, input.KeyGamepadLeftShoulder, true),
		makeAxisChange(0, input.GamepadAxisLeftX, 0.5),
		makeAxisChange(1, input.GamepadAxisLeftX, -0.75),
	)
	h.pump()
	h.expectAxis(first, input.GamepadAxisLeftX, 0.5)
	h.expectAxis(second, input.GamepadAxisLeftX, -0.75)
	h.expectAxis(input.Gamepad{}, input.GamepadAxisLeftX, -0.75)
	h.expectAxis(input.Gamepad{}, input.GamepadAxisLeftY, 0)
	h.expectAxis(input.Gamepad{}, input.GamepadAxis(200), 0)

	h.fake.gamepads.report(
		makeButtonChange(1, input.KeyGamepadLeftShoulder, true),
		makeButtonChange(1, input.KeyGamepadLeftShoulder, false),
	)
	h.pump()

	h.expectButton(first, input.KeyGamepadLeftShoulder, true, false, false)
	h.expectButton(second, input.KeyGamepadLeftShoulder, false, true, true)
	h.expectButton(input.Gamepad{}, input.KeyGamepadLeftShoulder, true, true, true)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: true})
	h.expectEdges("a tap while another gamepad holds the button", map[input.Key][2]bool{input.KeyGamepadLeftShoulder: {true, true}})
}

func TestWhileNoWindowHasTheFocusButtonsAreReleasedAndAxesAtRest(t *testing.T) {
	h := spawn(t, newFake())
	window := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(
		makeButtonChange(0, input.KeyGamepadLeftShoulder, true),
		makeAxisChange(0, input.GamepadAxisLeftX, 0.5),
	)
	h.pump()
	h.takePublished()

	h.fake.reportFocus(window, false)
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadRightShoulder, true))
	h.pump()
	h.expectPublished("the focus loss",
		platform.FocusEvent{Window: window},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, MadeUp: true},
	)
	h.expectButton(gamepad, input.KeyGamepadLeftShoulder, false, false, true)
	h.expectButton(gamepad, input.KeyGamepadRightShoulder, false, false, false)
	h.expectAxis(gamepad, input.GamepadAxisLeftX, 0)
	h.expectAxis(input.Gamepad{}, input.GamepadAxisLeftX, 0)

	h.fake.gamepads.report(
		makeAxisChange(0, input.GamepadAxisLeftX, -1),
		makeButtonChange(0, input.KeyGamepadWest, true),
	)
	h.pump()
	h.expectPublished("a run without the focus")
	h.expectAxis(gamepad, input.GamepadAxisLeftX, 0)
	h.expectGamepads(gamepad)

	h.fake.reportFocus(window, true)
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadWest, false), makeButtonChange(0, input.KeyGamepadWest, true))
	h.pump()
	h.expectPublished("the focus returning",
		platform.FocusEvent{Window: window, Focused: true},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadWest, Pressed: true},
	)
	h.expectAxis(gamepad, input.GamepadAxisLeftX, -1)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: false, input.KeyGamepadRightShoulder: false, input.KeyGamepadWest: true})

	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadLeftShoulder, false))
	h.pump()
	h.expectPublished("releasing a button the focus loss released")
}

func TestTheFocusMovingBetweenWindowsReleasesNoButton(t *testing.T) {
	h := spawn(t, newFake())
	second := h.open()
	first := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	h.fake.report(keyChange(first, input.KeyA, true, 0))
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadLeftShoulder, true))
	h.pump()
	h.takePublished()

	h.fake.reportFocus(first, false)
	h.fake.reportFocus(second, true)
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadRightShoulder, true))
	h.pump()

	h.expectPublished("the focus moving",
		platform.FocusEvent{Window: first},
		platform.FocusEvent{Window: second, Focused: true},
		input.KeyEvent{Window: first, Key: input.KeyA, MadeUp: true},
		input.KeyEvent{Window: second, Gamepad: gamepad, Key: input.KeyGamepadRightShoulder, Pressed: true},
	)
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: true, input.KeyGamepadRightShoulder: true})
}

func TestTheFocusedWindowGoingAwayReleasesButtonsWhenNoOtherHasTheFocus(t *testing.T) {
	h := spawn(t, newFake())
	h.open()
	window := h.openFocused()
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadLeftShoulder, true))
	h.pump()
	h.takePublished()

	h.close(window)

	h.expectPublished("the close",
		platform.WindowClosedEvent{Window: window},
		input.KeyEvent{Window: window, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, MadeUp: true},
	)
}

func TestARunWithNoWindowIsLeftAlone(t *testing.T) {
	h := spawn(t, newFake())
	gamepad := h.connect(0, input.GamepadTypeXbox, "")
	h.fake.gamepads.report(makeButtonChange(0, input.KeyGamepadLeftShoulder, true), makeAxisChange(0, input.GamepadAxisLeftX, 1))
	h.pump()
	h.expectPublished("a press with no window", input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, Pressed: true})
	h.expectAxis(gamepad, input.GamepadAxisLeftX, 1)

	window := h.open()
	h.takePublished()
	h.close(window)
	h.expectPublished("the last window closing", platform.WindowClosedEvent{Window: window})
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: true})
	h.expectAxis(gamepad, input.GamepadAxisLeftX, 1)

	h.pumpAfter(func(manager *platform.WindowManager, _ *input.HiddenPointers) {
		window = manager.Open(platform.WindowEntry{})
		h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window})
	})
	if h.manager.IsFocused(window) {
		t.Fatal("the window opened with the focus")
	}
	h.expectHeld(map[input.Key]bool{input.KeyGamepadLeftShoulder: false})
	if published := h.takePublished(); !slices.Contains(published, any(input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, MadeUp: true})) {
		t.Errorf("a window opening without the focus published %v, want the button's release, naming no window", published)
	}
}
