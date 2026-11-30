package gamepad

import "github.com/dvoyni/cog/plugins/input"

// slot is the gamepad of one slot as the last run reported it.
type slot struct {
	// device is the gamepad's, nil when none is connected.
	device device
	// reported is what its buttons and axes were reported to be.
	reported reading
}

// appendChanges makes device, nil for none, the gamepad of the slot numbered
// number, appends what that changes to changes, and answers it: the
// disconnection of another device and the connection of a new one, and then each
// button and axis not as it was last reported.
func (s *slot) appendChanges(changes []input.Change, number int, device device) []input.Change {
	if device != s.device {
		if s.device != nil {
			changes = append(changes, input.Change{Kind: input.ChangeGamepadDisconnected, Slot: number})
		}
		*s = slot{device: device}
		if device != nil {
			changes = append(changes, input.Change{Kind: input.ChangeGamepadConnected, Slot: number, GamepadType: device.gamepadType()})
		}
	}
	if device == nil {
		return changes
	}
	now := device.read()
	for index, held := range now.buttons {
		if held != s.reported.buttons[index] {
			changes = append(changes, input.Change{Kind: input.ChangeGamepadButton, Slot: number, Key: input.KeyGamepadSouth + input.Key(index), Pressed: held})
		}
	}
	for axis, value := range now.axes {
		if value != s.reported.axes[axis] {
			changes = append(changes, input.Change{Kind: input.ChangeGamepadAxis, Slot: number, Axis: input.GamepadAxis(axis), AxisValue: value})
		}
	}
	s.reported = now
	return changes
}
