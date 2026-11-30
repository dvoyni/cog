package gamepad

import (
	"sync/atomic"

	"github.com/dvoyni/cog/plugins/gamepad/internal/gamepad"
)

// machineDevicesTaken is whether a machineDeviceLayer has taken the machine's
// devices, whose state is the process's.
var machineDevicesTaken atomic.Bool

// machineDeviceLayer reads the machine's devices through the vendored device
// code.
type machineDeviceLayer struct {
	// ids are the devices of the last poll, by slot; their capacity is kept
	// between polls.
	ids []gamepad.ID
}

func (*machineDeviceLayer) init() error {
	if !machineDevicesTaken.CompareAndSwap(false, true) {
		return ErrListedTwice
	}
	return nil
}

func (*machineDeviceLayer) poll() error { return gamepad.Update(0, nil) }

func (l *machineDeviceLayer) appendDevices(devices []device) []device {
	l.ids = gamepad.AppendGamepadIDs(l.ids[:0])
	for _, id := range l.ids {
		gamepad := gamepad.Get(id)
		if !gamepad.IsStandardLayoutAvailable() {
			continue
		}
		for len(devices) < int(id) {
			devices = append(devices, nil)
		}
		devices = append(devices, machineDevice{Gamepad: gamepad})
	}
	return devices
}

func (*machineDeviceLayer) destroy() { machineDevicesTaken.Store(false) }
