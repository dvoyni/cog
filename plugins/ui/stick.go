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

// axes answers the axes of the stick, which is not StickNone.
func (stick Stick) axes() (x, y input.GamepadAxis) {
	if stick == StickRight {
		return input.GamepadAxisRightX, input.GamepadAxisRightY
	}
	return input.GamepadAxisLeftX, input.GamepadAxisLeftY
}
