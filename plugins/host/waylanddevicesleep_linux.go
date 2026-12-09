//go:build !android && (amd64 || arm64)

package host

// waylandDeviceSleep is the plugin's platform.DeviceSleepSocket on Wayland:
// while the device is kept awake, the session's screensaver is inhibited
// over D-Bus, and every window's surface has an idle-inhibit-unstable-v1
// inhibitor, which keeps the screen from idling while it is visible, where
// the compositor offers the protocol, as SDL keeps them off.
type waylandDeviceSleep struct {
	plugin *Plugin
}

// SetDeviceSleepAllowed lets the device sleep, where allowed is true, or
// keeps it awake, over the windows open and every window opened after.
func (d waylandDeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	d.plugin.native.wayland.keepAwake(!allowed)
}
