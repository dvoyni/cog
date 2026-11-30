package gamepad

import "github.com/dvoyni/cog/plugins/input"

// deviceSource is the input.GamepadSocket the plugin binds. A gamepad's slot is
// its device's in the device layer.
type deviceSource struct {
	plugin *Plugin
}

// AppendChanges polls the devices, appends what changed since its last call to
// changes, and answers it. When the poll fails it logs ErrDevicesFailed, every
// gamepad disconnects, and no call after polls.
func (s deviceSource) AppendChanges(changes []input.Change) []input.Change {
	plugin := s.plugin
	if plugin.failed {
		return changes
	}
	plugin.devices = plugin.devices[:0]
	if err := plugin.deviceLayer.poll(); err != nil {
		plugin.failed = true
		plugin.logger.LogErr(ErrDevicesFailed{Err: err})
	} else {
		plugin.devices = plugin.deviceLayer.appendDevices(plugin.devices)
	}
	for len(plugin.slots) < len(plugin.devices) {
		plugin.slots = append(plugin.slots, slot{})
	}
	for number := range plugin.slots {
		var gamepad device
		if number < len(plugin.devices) {
			gamepad = plugin.devices[number]
		}
		changes = plugin.slots[number].appendChanges(changes, number, gamepad)
	}
	return changes
}

// Name answers what the gamepad in slot calls itself, or empty.
func (s deviceSource) Name(slot int) string {
	if slot < 0 || slot >= len(s.plugin.slots) || s.plugin.slots[slot].device == nil {
		return ""
	}
	return s.plugin.slots[slot].device.name()
}
