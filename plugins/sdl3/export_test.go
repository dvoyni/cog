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

// EnterPointer pushes to SDL's queue the pointer's enter into window, as
// SDL_EVENT_WINDOW_MOUSE_ENTER naming its SDL window, for the next Pump to
// poll, and answers whether SDL took it and window is open. SDL's own mouse
// focus stays where it is. It runs on the main thread.
func EnterPointer(p *Plugin, window platform.Window) bool {
	return pushWindowEvent(p, window, sdl.EventWindowMouseEnter)
}

// LeavePointer pushes to SDL's queue the pointer's leaving window, as
// SDL_EVENT_WINDOW_MOUSE_LEAVE, as EnterPointer pushes its enter.
func LeavePointer(p *Plugin, window platform.Window) bool {
	return pushWindowEvent(p, window, sdl.EventWindowMouseLeave)
}

// pushWindowEvent pushes to SDL's queue an event of typ naming window's SDL
// window, and answers whether SDL took it and window is open.
func pushWindowEvent(p *Plugin, window platform.Window, typ sdl.EventType) bool {
	index := windowSystem{plugin: p}.find(window)
	if index < 0 {
		return false
	}
	var pushed sdl.Event
	pushed.Window().Type = typ
	pushed.Window().WindowID = p.windows[index].id
	return sdl.PushEvent(&pushed)
}

// ShownCursor answers the cursor SDL shows over its windows, an SDL_Cursor*
// to compare and never follow, whether it is SDL's default cursor, and
// whether it is visible. It runs on the main thread.
func ShownCursor() (cursor uintptr, isDefault, visible bool) {
	shown := sdl.GetCursor()
	return uintptr(shown), shown == sdl.GetDefaultCursor(), sdl.CursorVisible()
}

// VideoDriver answers the name of the video driver SDL started, "" before it
// started its video. It runs on the main thread.
func VideoDriver() string {
	return sdl.GetCurrentVideoDriver()
}
