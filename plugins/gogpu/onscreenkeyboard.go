package gogpu

import "github.com/dvoyni/cog/plugins/platform"

// onScreenKeyboard is the plugin's platform.OnScreenKeyboardSocket: the
// fork's keyboard of each window, which Android shows under the fork's
// org.gogpu.GoGPUActivity. Windows, macOS and Linux have none, so there it
// opens none.
type onScreenKeyboard struct {
	// plugin holds the windows the keyboard opens over.
	plugin *Plugin
}

// Show opens the keyboard of window's gogpu window, with the fork's
// Window.ShowOnScreenKeyboard, and answers whether it opened: on Android
// under GoGPUActivity, at the bottom of the screen whatever field is, and
// never on Windows, macOS and Linux, under a plain NativeActivity or for a
// window not open. What is typed on it arrives as the window's text and
// backspaces. It runs on any thread: the fork hands the call to Android's UI
// thread.
func (k onScreenKeyboard) Show(window platform.Window, field platform.Rect) bool {
	k.plugin.windowsMutex.Lock()
	defer k.plugin.windowsMutex.Unlock()
	shown, ok := k.plugin.windows[window]
	return ok && shown.ShowOnScreenKeyboard()
}

// Hide closes the keyboard of window's gogpu window, with the fork's
// Window.HideOnScreenKeyboard, if it is open. It runs on any thread, as Show
// does.
func (k onScreenKeyboard) Hide(window platform.Window) {
	k.plugin.windowsMutex.Lock()
	defer k.plugin.windowsMutex.Unlock()
	if hidden, ok := k.plugin.windows[window]; ok {
		hidden.HideOnScreenKeyboard()
	}
}

// CoveredArea answers the area the keyboard covers in window, from the
// bottom of the fork's Window.Insets: on Android, the window's width up to
// the keyboard's top while it shows, and empty while it is closed, on
// Windows, macOS and Linux and for a window not open. Android tells the
// keyboard's insets once it has opened, so it is still empty just after Show.
// It runs on any thread, as Show does.
func (k onScreenKeyboard) CoveredArea(window platform.Window) platform.Rect {
	k.plugin.windowsMutex.Lock()
	defer k.plugin.windowsMutex.Unlock()
	return k.plugin.coveredAreas[window]
}
