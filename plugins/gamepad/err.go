package gamepad

import (
	"errors"
	"fmt"
)

// ErrListedTwice is what Init fails with while another kernel of the process
// lists the plugin: the device code keeps one state for the whole process. Once
// that kernel is destroyed, another may list it.
var ErrListedTwice = errors.New("gamepad: another kernel of the process lists the plugin")

// ErrDevicesFailed reports that the device code failed as a whole, not one
// gamepad. It is logged once: every gamepad is reported disconnected, and no
// device is read again.
type ErrDevicesFailed struct {
	// Err is what it failed with.
	Err error
}

func (e ErrDevicesFailed) Error() string {
	return fmt.Sprintf("gamepad: the devices failed, and no gamepad is read from here on: %v", e.Err)
}

func (e ErrDevicesFailed) Unwrap() error { return e.Err }
