package input

// StickDirection is one way a stick is pushed, which a KeyboardGamepad maps a
// key to. The zero StickDirection is none.
type StickDirection uint8

const (
	// LeftStickUp pushes the left stick up, GamepadAxisLeftY to -1.
	LeftStickUp StickDirection = iota + 1
	// LeftStickDown pushes the left stick down, GamepadAxisLeftY to 1.
	LeftStickDown
	// LeftStickLeft pushes the left stick left, GamepadAxisLeftX to -1.
	LeftStickLeft
	// LeftStickRight pushes the left stick right, GamepadAxisLeftX to 1.
	LeftStickRight
	// RightStickUp pushes the right stick up, GamepadAxisRightY to -1.
	RightStickUp
	// RightStickDown pushes the right stick down, GamepadAxisRightY to 1.
	RightStickDown
	// RightStickLeft pushes the right stick left, GamepadAxisRightX to -1.
	RightStickLeft
	// RightStickRight pushes the right stick right, GamepadAxisRightX to 1.
	RightStickRight

	// stickDirectionCount is how many StickDirection values there are, the zero
	// one included: one past the last.
	stickDirectionCount
)

// isValid answers whether d is one of the StickDirections, which the zero one is
// not.
func (d StickDirection) isValid() bool { return d > 0 && d < stickDirectionCount }

// axis answers the axis d moves, and where to.
func (d StickDirection) axis() (GamepadAxis, float32) {
	switch d {
	case LeftStickUp:
		return GamepadAxisLeftY, -1
	case LeftStickDown:
		return GamepadAxisLeftY, 1
	case LeftStickLeft:
		return GamepadAxisLeftX, -1
	case LeftStickRight:
		return GamepadAxisLeftX, 1
	case RightStickUp:
		return GamepadAxisRightY, -1
	case RightStickDown:
		return GamepadAxisRightY, 1
	case RightStickLeft:
		return GamepadAxisRightX, -1
	default:
		return GamepadAxisRightX, 1
	}
}
