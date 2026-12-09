//go:build !android && (amd64 || arm64)

package host

// x11DeviceSleep is the plugin's platform.DeviceSleepSocket on X11: while
// the device is kept awake, the session's screensaver is inhibited over
// D-Bus, and the server's suspended with MIT-SCREEN-SAVER and reset every
// x11ScreenSaverResetInterval, as SDL keeps them off, for a window shown or
// not.
type x11DeviceSleep struct {
	plugin *Plugin
}

// SetDeviceSleepAllowed lets the device sleep, where allowed is true, or
// keeps it awake, over the connection to the X server, or from its connect
// where none is made yet.
func (d x11DeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	d.plugin.native.x11.keepAwake(!allowed)
}
