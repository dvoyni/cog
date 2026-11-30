package input

// gamepadState is one gamepad as the last run left it.
type gamepadState struct {
	gamepad Gamepad
	// connected is false for a gamepad that disconnected during the last run,
	// which is kept for that run's edges alone.
	connected bool
	// slot is the one the GamepadSocket reports the gamepad in.
	slot int
	name string
	// gamepadType is what is printed on its buttons.
	gamepadType GamepadType
	buttons     keyLevels
	// axes is where each axis is, as the GamepadSocket last reported it,
	// whether or not a window has the focus.
	axes [gamepadAxisCount]float32
}
