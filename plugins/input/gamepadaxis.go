package input

// GamepadAxis is one analog input of a gamepad: where a stick is along one
// direction, from -1 to 1, left and up negative, or how far a trigger is
// pulled, from 0 to 1. A trigger is also a Key, KeyGamepadLeftTrigger or
// KeyGamepadRightTrigger.
type GamepadAxis uint8

const (
	// GamepadAxisLeftX is the left stick's, left negative.
	GamepadAxisLeftX GamepadAxis = iota
	// GamepadAxisLeftY is the left stick's, up negative.
	GamepadAxisLeftY
	// GamepadAxisRightX is the right stick's, left negative.
	GamepadAxisRightX
	// GamepadAxisRightY is the right stick's, up negative.
	GamepadAxisRightY
	// GamepadAxisLeftTrigger is the left trigger's, 0 released.
	GamepadAxisLeftTrigger
	// GamepadAxisRightTrigger is the right trigger's, 0 released.
	GamepadAxisRightTrigger

	// gamepadAxisCount is how many GamepadAxis values there are: one past the
	// last.
	gamepadAxisCount
)
