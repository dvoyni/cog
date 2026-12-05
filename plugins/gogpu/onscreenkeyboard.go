package gogpu

import "github.com/dvoyni/cog/plugins/platform"

// onScreenKeyboard is the plugin's platform.OnScreenKeyboardSocket. It opens
// none, on every system for now: a desktop has no system keyboard, and
// Android's waits for the fork's call that shows it.
type onScreenKeyboard struct {
	// plugin holds the windows a keyboard would open over; one that opens
	// none reads nothing of it.
	plugin *Plugin
}

// Show opens nothing, and answers false.
func (onScreenKeyboard) Show(window platform.Window, field platform.Rect) bool { return false }

// Hide does nothing: no keyboard is open.
func (onScreenKeyboard) Hide(window platform.Window) {}

// CoveredArea answers the empty Rect: no keyboard covers anything.
func (onScreenKeyboard) CoveredArea(window platform.Window) platform.Rect { return platform.Rect{} }
