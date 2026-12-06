//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// Handlers holds the subscriptions sdl3 makes to events other plugins
// publish, so a plugin listed after it orders its own handlers around them:
//
//	handlers, _ := configurator.Resource[sdl3.Handlers]()
//	configurator.OrderSubscriptions(handlers.QuitSDL, mine)
type Handlers struct {
	// QuitSDL handles platform.StopWindowSystemEvent: it schedules, on the
	// main thread, the destruction of the windows still open and SDL_Quit,
	// which closes the display, after the jobs of the handlers before it and
	// of platform.ReleaseNativeHandlesEvent's.
	QuitSDL kernel.Sub[platform.StopWindowSystemEvent]
}
