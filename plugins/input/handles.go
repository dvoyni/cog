package input

// Gamepad names one connected gamepad: an opaque, pointer-free handle, given
// by input to each connection from a counter that is never reused. A gamepad
// unplugged and plugged back in is a new Gamepad, and one kept past its
// disconnection names nothing. The zero Gamepad names none, and in State's
// getters means any.
type Gamepad struct {
	id uint64
}
