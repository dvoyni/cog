package ui

import "github.com/dvoyni/cog/plugins/input"

// Stick is a stick of a gamepad, or none.
type Stick uint8

const (
	// StickNone is no stick.
	StickNone Stick = iota
	// StickLeft is the left stick, and StickRight the right one.
	StickLeft
	StickRight
)

// isValid is whether the stick is one of the Sticks.
func (stick Stick) isValid() bool { return stick <= StickRight }

// read answers where state has the stick of gamepad, or of any for the zero one, along each axis,
// at rest for StickNone.
func (stick Stick) read(state *input.State, gamepad input.Gamepad) (x, y float32) {
	switch stick {
	case StickLeft:
		return state.GamepadAxis(gamepad, input.GamepadAxisLeftX), state.GamepadAxis(gamepad, input.GamepadAxisLeftY)
	case StickRight:
		return state.GamepadAxis(gamepad, input.GamepadAxisRightX), state.GamepadAxis(gamepad, input.GamepadAxisRightY)
	}
	return 0, 0
}
