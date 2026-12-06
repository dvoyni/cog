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
	index := windowSystem{plugin: p}.find(window)
	if index < 0 {
		return false
	}
	var request sdl.Event
	request.Window().Type = sdl.EventWindowCloseRequested
	request.Window().WindowID = p.windows[index].id
	return sdl.PushEvent(&request)
}

// VideoDriver answers the name of the video driver SDL started, "" before it
// started its video. It runs on the main thread.
func VideoDriver() string {
	return sdl.GetCurrentVideoDriver()
}
