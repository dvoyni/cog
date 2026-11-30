package input

// keyboardGamepadTarget is what one key presses on the keyboard gamepad: a
// button or a stick direction, or, zero, nothing.
type keyboardGamepadTarget struct {
	button    Key
	direction StickDirection
}

// axis answers the axis a press of t moves and where to, and false when it moves
// none, as a button but a trigger does.
func (t keyboardGamepadTarget) axis() (GamepadAxis, float32, bool) {
	switch {
	case t.direction.isValid():
		axis, value := t.direction.axis()
		return axis, value, true
	case t.button == KeyGamepadLeftTrigger:
		return GamepadAxisLeftTrigger, 1, true
	case t.button == KeyGamepadRightTrigger:
		return GamepadAxisRightTrigger, 1, true
	}
	return 0, 0, false
}
