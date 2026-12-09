//go:build amd64 || arm64

package host

// androidDeviceSleep is Android's DeviceSleepSocket: it keeps the screen on
// while the activity's window is shown, FLAG_KEEP_SCREEN_ON on every
// activity's window, as currentActivity sets it, the one alive and each made
// after, or lets it sleep after the phone's own screen timeout.
type androidDeviceSleep struct{}

// SetDeviceSleepAllowed lets the screen sleep, where allowed is true, or
// keeps it on while an activity's window is shown.
func (androidDeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	currentActivity.setScreenKeptOn(!allowed)
}
