package input_test

import (
	"encoding/json"
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// makeAxes answers the axes of a gamepad, each at rest but leftX.
func makeAxes(leftX float32) []input.GamepadAxisEntry {
	return []input.GamepadAxisEntry{
		{Axis: input.GamepadAxisLeftX, Value: leftX},
		{Axis: input.GamepadAxisLeftY},
		{Axis: input.GamepadAxisRightX},
		{Axis: input.GamepadAxisRightY},
		{Axis: input.GamepadAxisLeftTrigger},
		{Axis: input.GamepadAxisRightTrigger},
	}
}

// makeTriggerAxes answers the axes of a gamepad, each at rest but the right
// trigger.
func makeTriggerAxes(rightTrigger float32) []input.GamepadAxisEntry {
	axes := makeAxes(0)
	axes[input.GamepadAxisRightTrigger].Value = rightTrigger
	return axes
}

// With nothing held, input_state answers each list empty, not absent, and
// every window's pointer outside it, by the window's title.
func TestInputStateAnswersNothingHeldAsEmptyLists(t *testing.T) {
	h := spawnSources(t)

	got, err := h.caller.caller.Call[input.StateResponse](h.kernel, input.PluginName, "state", input.StateRequest{})
	if err != nil {
		t.Fatal(err)
	}
	encoded, err := json.Marshal(got)
	if err != nil {
		t.Fatal(err)
	}
	want := `{"keys":[],"modifiers":[],"pointers":[{"window":"first","x":0,"y":0,"inside":false},{"window":"second","x":0,"y":0,"inside":false}],"gamepads":[]}`
	if string(encoded) != want {
		t.Errorf("input_state answered %s, want %s", encoded, want)
	}
}

// input_state answers the keys, modifiers, pointers and gamepads as the
// sources set them, and follows their releases, leaves and disconnections.
func TestInputStateAnswersWhatTheSourcesSet(t *testing.T) {
	h := spawnSources(t)

	h.keyboardMouse.SetModifiers(input.ModifierCapsLock)
	h.keyboardMouse.MovePointer(h.second, platform.Point{X: 10, Y: 20})
	h.keyboardMouse.PressKey(h.second, input.KeyLeftShift)
	h.keyboardMouse.PressKey(h.second, input.KeyW)
	h.keyboardMouse.PressKey(h.second, input.KeyMouseLeft)
	slot := h.gamepads.Connect(input.GamepadTypeXbox, "Pad")
	h.gamepads.PressButton(slot, input.KeyGamepadSouth)
	h.gamepads.MoveAxis(slot, input.GamepadAxisLeftX, -0.5)
	h.pump()
	h.expectState("keys pressed, the pointer moved in and a gamepad played", input.StateResponse{
		Keys:      []input.HeldKeyEntry{{Key: input.KeyW}, {Key: input.KeyLeftShift}, {Key: input.KeyMouseLeft}},
		Modifiers: []string{"ModifierShift", "ModifierCapsLock"},
		Pointers: []input.PointerEntry{
			{Window: "first"},
			{Window: "second", X: 10, Y: 20, Inside: true},
		},
		Gamepads: []input.GamepadEntry{{
			Slot:    slot,
			Name:    "Pad",
			Type:    "GamepadTypeXbox",
			Buttons: []input.Key{input.KeyGamepadSouth, input.KeyGamepadOK},
			Axes:    makeAxes(-0.5),
		}},
	})

	h.keyboardMouse.ReleaseKey(h.second, input.KeyLeftShift)
	h.keyboardMouse.MovePointerOut()
	h.gamepads.Disconnect(slot)
	h.pump()
	h.expectState("Shift released, the pointer moved out and the gamepad disconnected", input.StateResponse{
		Keys:      []input.HeldKeyEntry{{Key: input.KeyW}, {Key: input.KeyMouseLeft}},
		Modifiers: []string{"ModifierCapsLock"},
		Pointers: []input.PointerEntry{
			{Window: "first"},
			{Window: "second", X: 10, Y: 20},
		},
		Gamepads: []input.GamepadEntry{},
	})
}
