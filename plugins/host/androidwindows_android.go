//go:build amd64 || arm64

package host

import (
	"errors"
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
)

// androidWindows is the plugin's platform.WindowsSocket on Android: its one
// window is the activity's, drawn into through the activity's native window,
// which NativeActivity's callbacks keep in shownWindow. platform calls it on
// the main thread alone.
type androidWindows struct {
	unbuiltWindows
	// plugin holds the window open.
	plugin *Plugin
}

// Open opens window as the activity's, the one window there is, and reports
// it open from the next Pump with an empty native handle and zero sizes,
// whatever its entry asks: its title, size, fullscreen and hiding have no
// counterpart on Android. Its first handle and its sizes come from later
// Pumps, once Android has given the activity its native window. It answers
// an error while another window is open.
func (w androidWindows) Open(window platform.Window, _ platform.WindowEntry) error {
	state := &w.plugin.native
	if state.window != (platform.Window{}) {
		return fmt.Errorf("host: opening %v while %v is open: Android has one window", window, state.window)
	}
	state.window = window
	return nil
}

// Change does nothing: a window's title, size, fullscreen and hiding have no
// counterpart on Android.
func (androidWindows) Change(platform.Window, platform.WindowEntry, platform.WindowEntry) error {
	return nil
}

// SetCursor does nothing: Android shows no cursor.
func (androidWindows) SetCursor(platform.Window, platform.CursorRequest) error { return nil }

// SetCursorPosition answers errors.ErrUnsupported: Android shows no cursor.
func (androidWindows) SetCursorPosition(platform.Window, platform.Point) error {
	return errors.ErrUnsupported
}

// Close forgets window and what the plugin reported of it, leaving the
// activity's native window as it is. It reports nothing, as
// platform.WindowsSocket says; a window not open is left alone.
func (w androidWindows) Close(window platform.Window) error {
	if w.plugin.native.window == window {
		w.plugin.native = nativeState{}
	}
	return nil
}

// ReleaseNativeHandle does nothing: the plugin never empties a window's
// handle yet.
func (androidWindows) ReleaseNativeHandle(platform.Window) {}

// Pump appends to changes, for the window open, its open, with an empty
// native handle and zero sizes, from the first Pump after Open; then the
// activity's native window as its handle, once Android has given one; and
// its sizes where they differ from those last reported; and answers it. It
// allocates nothing once changes has room.
func (w androidWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	state := &w.plugin.native
	if state.window == (platform.Window{}) {
		return changes
	}
	if !state.openReported {
		state.openReported = true
		changes = append(changes, platform.WindowChange{
			Kind:   platform.WindowChangeOpened,
			Window: state.window,
			Native: platform.NativeHandle{System: platform.WindowSystemAndroid},
		})
	}
	nativeWindow, sizes := shownWindow.read()
	if !state.handleReported && nativeWindow != 0 {
		state.handleReported = true
		changes = append(changes, platform.WindowChange{
			Kind:   platform.WindowChangeNativeHandle,
			Window: state.window,
			Native: platform.NativeHandle{System: platform.WindowSystemAndroid, Window: nativeWindow},
		})
	}
	if sizes != state.reportedSizes {
		state.reportedSizes = sizes
		changes = append(changes, platform.WindowChange{
			Kind:            platform.WindowChangeResize,
			Window:          state.window,
			Size:            sizes.size,
			FramebufferSize: sizes.framebuffer,
			Scale:           sizes.scale,
		})
	}
	return changes
}
