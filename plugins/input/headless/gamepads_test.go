package headless_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
)

func TestGamepadsAreConnectedPressedMovedAndDisconnected(t *testing.T) {
	h := newHarness(t)
	slot := h.gamepads.Connect(input.GamepadTypePlayStation, "PS5 Controller")
	other := h.gamepads.Connect(input.GamepadTypeXbox, "Xbox Controller")
	h.pump()
	connected := slices.Collect(h.state.Gamepads())
	if len(connected) != 2 {
		t.Fatalf("the gamepads are %v, want two", connected)
	}
	h.expectPublished(
		input.GamepadConnectedEvent{Gamepad: connected[0], Type: input.GamepadTypePlayStation},
		input.GamepadConnectedEvent{Gamepad: connected[1], Type: input.GamepadTypeXbox},
	)
	if h.state.GamepadName(connected[0]) != "PS5 Controller" || h.state.GamepadName(connected[1]) != "Xbox Controller" {
		t.Errorf("the gamepads are named %q and %q", h.state.GamepadName(connected[0]), h.state.GamepadName(connected[1]))
	}

	h.gamepads.PressButton(slot, input.KeyGamepadLeftShoulder)
	h.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, -0.5)
	h.gamepads.PressButton(other, input.KeyGamepadStart)
	h.gamepads.ReleaseButton(other, input.KeyGamepadStart)
	h.expectPublished(
		input.KeyEvent{Window: h.second, Gamepad: connected[0], Key: input.KeyGamepadLeftShoulder, Pressed: true},
		input.KeyEvent{Window: h.second, Gamepad: connected[1], Key: input.KeyGamepadStart, Pressed: true},
		input.KeyEvent{Window: h.second, Gamepad: connected[1], Key: input.KeyGamepadStart},
	)
	if got := h.state.GamepadAxis(connected[0], input.GamepadAxisLeftX); got != -0.5 {
		t.Errorf("the left stick is at %v, want -0.5", got)
	}

	h.gamepads.Disconnect(slot)
	if again := h.gamepads.Connect(input.GamepadTypePlayStation, "PS5 Controller"); again != slot {
		t.Errorf("the gamepad plugged back in is in slot %d, want the one freed, %d", again, slot)
	}
	h.pump()
	now := slices.Collect(h.state.Gamepads())
	if len(now) != 2 || now[0] != connected[1] || now[1] == connected[0] {
		t.Fatalf("the gamepads are %v, want %v and a new one", now, connected[1])
	}
	h.expectPublished(
		input.KeyEvent{Window: h.second, Gamepad: connected[0], Key: input.KeyGamepadLeftShoulder, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: connected[0]},
		input.GamepadConnectedEvent{Gamepad: now[1], Type: input.GamepadTypePlayStation},
	)
}

func TestNoWindowWithTheFocusPutsGamepadsAtRest(t *testing.T) {
	h := newHarness(t)
	slot := h.gamepads.Connect(input.GamepadTypeXbox, "")
	h.gamepads.PressButton(slot, input.KeyGamepadLeftShoulder)
	h.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, 1)
	h.pump()
	if !h.state.IsHeld(input.KeyGamepadLeftShoulder) {
		t.Fatal("the button is not held")
	}

	h.windows.SetFocused(h.second, false)
	h.pump()
	if h.state.IsHeld(input.KeyGamepadLeftShoulder) || h.state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftX) != 0 {
		t.Error("the gamepad is played with no window focused")
	}

	h.windows.SetFocused(h.first, true)
	h.pump()
	if h.state.IsHeld(input.KeyGamepadLeftShoulder) || h.state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftX) != 1 {
		t.Error("the focus returned, and the button is held or the axis at rest")
	}
}

func TestPlayingAGamepadNotConnectedPanics(t *testing.T) {
	gamepads := headless.NewGamepads()
	slot := gamepads.Connect(input.GamepadTypeXbox, "")
	gamepads.Disconnect(slot)
	for name, play := range map[string]func(){
		"PressButton":   func() { gamepads.PressButton(slot, input.KeyGamepadLeftShoulder) },
		"ReleaseButton": func() { gamepads.ReleaseButton(slot, input.KeyGamepadLeftShoulder) },
		"MoveAxis":      func() { gamepads.MoveAxis(slot, input.GamepadAxisLeftX, 1) },
		"Disconnect":    func() { gamepads.Disconnect(slot) },
	} {
		t.Run(name, func(t *testing.T) {
			defer func() {
				if recover() == nil {
					t.Error("no panic")
				}
			}()
			play()
		})
	}
}

func TestGamepadCallsFromAnotherGoroutineReachTheRunsInOrder(t *testing.T) {
	h := newHarness(t)
	const tapCount = 50
	h.pumpWhile(func() {
		for range tapCount {
			slot := h.gamepads.Connect(input.GamepadTypeXbox, "Xbox Controller")
			h.gamepads.PressButton(slot, input.KeyGamepadLeftShoulder)
			h.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, 1)
			h.gamepads.ReleaseButton(slot, input.KeyGamepadLeftShoulder)
			h.gamepads.Disconnect(slot)
		}
	})
	var gamepad input.Gamepad
	var want []any
	for _, event := range h.published {
		if event, ok := event.(input.GamepadConnectedEvent); ok {
			gamepad = event.Gamepad
			want = append(want,
				input.GamepadConnectedEvent{Gamepad: gamepad, Type: input.GamepadTypeXbox},
				input.KeyEvent{Window: h.second, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder, Pressed: true},
				input.KeyEvent{Window: h.second, Gamepad: gamepad, Key: input.KeyGamepadLeftShoulder},
				input.GamepadDisconnectedEvent{Gamepad: gamepad},
			)
		}
	}
	if len(want) != 4*tapCount || !slices.Equal(h.published, want) {
		t.Errorf("the runs published\n%v\nwant %d taps\n%v", h.published, tapCount, want)
	}
}
