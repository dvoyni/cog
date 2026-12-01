package gamepad

import (
	"errors"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

func TestDevicesAreGamepads(t *testing.T) {
	h, layer := spawnOverFake(t)
	layer.devices = []*fakeDevice{
		nil,
		{deviceName: "DualSense", deviceType: input.GamepadTypePlayStation},
		nil,
		{deviceName: "Pro Controller", deviceType: input.GamepadTypeSwitch},
	}
	h.run()
	gamepads := h.gamepads()
	if len(gamepads) != 2 {
		t.Fatalf("the gamepads are %v, want two", gamepads)
	}
	h.expectPublished(
		input.GamepadConnectedEvent{Gamepad: gamepads[0], Type: input.GamepadTypePlayStation},
		input.GamepadConnectedEvent{Gamepad: gamepads[1], Type: input.GamepadTypeSwitch},
	)
	if h.state.GamepadName(gamepads[0]) != "DualSense" || h.state.GamepadName(gamepads[1]) != "Pro Controller" {
		t.Errorf("the gamepads are named %q and %q", h.state.GamepadName(gamepads[0]), h.state.GamepadName(gamepads[1]))
	}
	h.run()
	h.expectPublished()
}

func TestWhatChangedOnAGamepadIsReported(t *testing.T) {
	h, layer := spawnOverFake(t)
	played := &fakeDevice{deviceType: input.GamepadTypeXbox}
	// What is already held and away from rest is reported with the connection.
	played.hold(input.KeyGamepadGuide, true)
	played.now.axes[input.GamepadAxisRightTrigger] = 1
	layer.devices = []*fakeDevice{played}
	h.run()
	gamepad := h.gamepads()[0]
	h.expectPublished(
		input.GamepadConnectedEvent{Gamepad: gamepad, Type: input.GamepadTypeXbox},
		input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadGuide, Pressed: true},
	)
	if got := h.state.GamepadAxis(gamepad, input.GamepadAxisRightTrigger); got != 1 {
		t.Errorf("the right trigger is at %v, want 1", got)
	}

	played.hold(input.KeyGamepadDpadLeft, true)
	played.hold(input.KeyGamepadGuide, false)
	played.now.axes[input.GamepadAxisLeftY] = -0.5
	h.run()
	h.expectPublished(
		input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadDpadLeft, Pressed: true},
		input.KeyEvent{Gamepad: gamepad, Key: input.KeyGamepadGuide},
	)
	if got := h.state.GamepadAxis(gamepad, input.GamepadAxisLeftY); got != -0.5 {
		t.Errorf("the left stick is at %v, want -0.5", got)
	}

	played.now.axes[input.GamepadAxisLeftY] = 0
	h.run()
	h.expectPublished()
	if got := h.state.GamepadAxis(gamepad, input.GamepadAxisLeftY); got != 0 {
		t.Errorf("the left stick is at %v, want 0", got)
	}
}

func TestDeviceUnpluggedDisconnects(t *testing.T) {
	h, layer := spawnOverFake(t)
	unplugged := &fakeDevice{}
	unplugged.hold(input.KeyGamepadStart, true)
	layer.devices = []*fakeDevice{unplugged, {}}
	h.run()
	gamepads := h.gamepads()
	h.takePublished()

	layer.devices[0] = nil
	h.run()
	h.expectPublished(
		input.KeyEvent{Gamepad: gamepads[0], Key: input.KeyGamepadStart, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: gamepads[0]},
	)
	layer.devices = nil
	h.run()
	h.expectPublished(input.GamepadDisconnectedEvent{Gamepad: gamepads[1]})

	layer.devices = []*fakeDevice{unplugged}
	h.run()
	again := h.gamepads()[0]
	if again == gamepads[0] {
		t.Error("the gamepad plugged back in is the one unplugged")
	}
	h.expectPublished(
		input.GamepadConnectedEvent{Gamepad: again},
		input.KeyEvent{Gamepad: again, Key: input.KeyGamepadStart, Pressed: true},
	)
}

func TestDeviceReplacedInItsSlotIsAnotherGamepad(t *testing.T) {
	h, layer := spawnOverFake(t)
	replaced := &fakeDevice{deviceName: "Xbox Controller", deviceType: input.GamepadTypeXbox}
	replaced.hold(input.KeyGamepadLeftShoulder, true)
	layer.devices = []*fakeDevice{replaced}
	h.run()
	before := h.gamepads()[0]
	h.takePublished()

	// The other holds the same button, which is a press of its own.
	replacement := &fakeDevice{deviceName: "DualSense", deviceType: input.GamepadTypePlayStation}
	replacement.hold(input.KeyGamepadLeftShoulder, true)
	layer.devices = []*fakeDevice{replacement}
	h.run()
	gamepads := h.gamepads()
	if len(gamepads) != 1 || gamepads[0] == before {
		t.Fatalf("the gamepads are %v, want one that is not %v", gamepads, before)
	}
	h.expectPublished(
		input.KeyEvent{Gamepad: before, Key: input.KeyGamepadLeftShoulder, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: before},
		input.GamepadConnectedEvent{Gamepad: gamepads[0], Type: input.GamepadTypePlayStation},
		input.KeyEvent{Gamepad: gamepads[0], Key: input.KeyGamepadLeftShoulder, Pressed: true},
	)
	if got := h.state.GamepadName(gamepads[0]); got != "DualSense" {
		t.Errorf("the gamepad is named %q, want that of the device now plugged in", got)
	}
}

func TestDeviceLayerFailingDisconnectsEveryGamepadAndStops(t *testing.T) {
	h, layer := spawnOverFake(t)
	held := &fakeDevice{}
	held.hold(input.KeyGamepadStart, true)
	held.now.axes[input.GamepadAxisLeftX] = 1
	layer.devices = []*fakeDevice{held, {}}
	h.run()
	gamepads := h.gamepads()
	h.takePublished()

	layer.err = errors.New("the layer fails")
	h.run()
	logged := h.takeLogged()
	var failed ErrDevicesFailed
	if len(logged) != 1 || !errors.As(logged[0], &failed) || !errors.Is(failed, layer.err) {
		t.Errorf("logged %v, want ErrDevicesFailed once, of %v", logged, layer.err)
	}
	h.expectPublished(
		input.KeyEvent{Gamepad: gamepads[0], Key: input.KeyGamepadStart, MadeUp: true},
		input.GamepadDisconnectedEvent{Gamepad: gamepads[0]},
		input.GamepadDisconnectedEvent{Gamepad: gamepads[1]},
	)
	if h.state.GamepadAxis(input.Gamepad{}, input.GamepadAxisLeftX) != 0 {
		t.Error("the left stick is not at rest")
	}

	layer.err = nil
	pollCount := layer.pollCount
	h.run()
	h.expectPublished()
	if layer.pollCount != pollCount {
		t.Error("the devices are polled after the layer failed")
	}
}

// Name answers for a slot with no gamepad.
func TestSlotWithNoGamepadHasNoName(t *testing.T) {
	_, layer := spawnOverFake(t)
	plugin := &Plugin{deviceLayer: layer}
	source := deviceSource{plugin: plugin}
	layer.devices = []*fakeDevice{nil, {deviceName: "Xbox Controller"}}
	source.AppendChanges(nil)
	for slot, want := range map[int]string{-1: "", 0: "", 1: "Xbox Controller", 2: ""} {
		if got := source.Name(slot); got != want {
			t.Errorf("the gamepad in slot %d is named %q, want %q", slot, got, want)
		}
	}
}
