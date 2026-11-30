package gamepad

import "github.com/dvoyni/cog/plugins/input"

// buttonCount is how many buttons the standard layout has, and axisCount how
// many axes.
const (
	buttonCount = input.KeyGamepadGuide - input.KeyGamepadSouth + 1
	axisCount   = input.GamepadAxisRightTrigger + 1
)

// device is one device of the standard layout, as the last poll read it. It is
// comparable: two are equal when they are one device that stayed plugged in.
type device interface {
	// name answers what it calls itself.
	name() string
	// gamepadType answers what is printed on its buttons.
	gamepadType() input.GamepadType
	// read answers its buttons and axes.
	read() reading
}

// reading is a gamepad's buttons and axes at one moment. The zero reading is
// that of a gamepad just connected, no button held and every axis at 0.
type reading struct {
	// buttons is whether each button is held, by its place from
	// input.KeyGamepadSouth.
	buttons [buttonCount]bool
	// axes is where each axis is.
	axes [axisCount]float32
}
