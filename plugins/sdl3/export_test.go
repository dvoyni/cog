//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sdl3/internal/sdl"
)

// RequestClose pushes to SDL's queue the close request the window manager
// sends at the user's close of window, as SDL_EVENT_WINDOW_CLOSE_REQUESTED
// naming its SDL window, for the next Pump to poll, and answers whether SDL
// took it and window is open. It runs on the main thread.
func RequestClose(p *Plugin, window platform.Window) bool {
	return pushWindowEvent(p, window, sdl.EventWindowCloseRequested)
}

// ReportFocus pushes to SDL's queue window's gain of the keyboard focus, or
// its loss when focused is false, as the system sends it, for the next Pump
// to poll, and answers whether SDL took it and window is open. It runs on the
// main thread.
func ReportFocus(p *Plugin, window platform.Window, focused bool) bool {
	if focused {
		return pushWindowEvent(p, window, sdl.EventWindowFocusGained)
	}
	return pushWindowEvent(p, window, sdl.EventWindowFocusLost)
}

// pushWindowEvent pushes to SDL's queue a window event of kind naming
// window's SDL window, and answers whether SDL took it and window is open.
func pushWindowEvent(p *Plugin, window platform.Window, kind sdl.EventType) bool {
	index := windowSystem{plugin: p}.find(window)
	if index < 0 {
		return false
	}
	var event sdl.Event
	event.Window().Type = kind
	event.Window().WindowID = p.windows[index].id
	return sdl.PushEvent(&event)
}

// Title answers the title the system shows on window, as SDL tells it, ""
// for a window not open. It runs on the main thread.
func Title(p *Plugin, window platform.Window) string {
	index := windowSystem{plugin: p}.find(window)
	if index < 0 {
		return ""
	}
	return sdl.GetWindowTitle(p.windows[index].handle)
}

// Shown answers whether the system shows window, as SDL tells it, false for
// a window not open. It runs on the main thread.
func Shown(p *Plugin, window platform.Window) bool {
	index := windowSystem{plugin: p}.find(window)
	return index >= 0 && sdl.GetWindowFlags(p.windows[index].handle)&sdl.WindowHidden == 0
}

// VideoDriver answers the name of the video driver SDL started, "" before it
// started its video. It runs on the main thread.
func VideoDriver() string {
	return sdl.GetCurrentVideoDriver()
}
