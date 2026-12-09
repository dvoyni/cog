//go:build amd64 || arm64

package host

// appKitDeviceSleep is the plugin's platform.DeviceSleepSocket on macOS:
// while the device is kept awake, the process holds IOKit's
// PreventUserIdleDisplaySleep assertion, which keeps the display awake and
// the screensaver off, a window shown or not, as SDL does.
type appKitDeviceSleep struct {
	plugin *Plugin
}

// SetDeviceSleepAllowed lets the display sleep, where allowed is true, or
// keeps it awake.
func (d appKitDeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	d.plugin.native.keepDisplayAwake(!allowed)
}
