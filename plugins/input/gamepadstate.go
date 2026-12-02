package input

// gamepadState is one gamepad as the last run left it.
type gamepadState struct {
	gamepad Gamepad
	// connected is false for a gamepad that disconnected during the last run,
	// which is kept for that run's edges alone.
	connected bool
	// slot is the one the GamepadSocket reports the gamepad in, which means
	// nothing for the keyboard gamepad and the agent's.
	slot int
	name string
	// gamepadType is what is printed on its buttons.
	gamepadType GamepadType
	// agent is whether it is the agent's gamepad, which input_send's steps
	// press and move.
	agent   bool
	buttons keyLevels
	// axes is where each axis is, as the GamepadSocket last reported it,
	// whether or not a window has the focus, as the keyboard gamepad's keys
	// hold it, or where the agent put it.
	axes [gamepadAxisCount]float32
}

// isKeyboard answers whether g is the keyboard gamepad.
func (g *gamepadState) isKeyboard() bool { return g.gamepadType == GamepadTypeKeyboard }

// isFromSocket answers whether the GamepadSocket reports g, which the focus
// rules hold to: it is neither the keyboard gamepad nor the agent's, input's
// own.
func (g *gamepadState) isFromSocket() bool { return !g.isKeyboard() && !g.agent }
