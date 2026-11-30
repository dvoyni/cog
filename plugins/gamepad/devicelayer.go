package gamepad

// deviceLayer is how the plugin reads devices.
type deviceLayer interface {
	// init takes the devices for a kernel, and fails while another has them.
	init() error
	// poll reads every device, and finds those plugged in or unplugged since
	// the last call. An error is the layer's as a whole, not one device's.
	poll() error
	// appendDevices appends the devices of the last poll that have the standard
	// layout to devices, each at its slot, nil for one with none, and answers it.
	appendDevices(devices []device) []device
	// destroy gives the devices up.
	destroy()
}
