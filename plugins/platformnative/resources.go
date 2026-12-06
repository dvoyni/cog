//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// Handlers holds the subscriptions platformnative makes to events other
// plugins publish, so a plugin listed after it orders its own handlers around
// them:
//
//	handlers, _ := configurator.Resource[platformnative.Handlers]()
//	configurator.OrderSubscriptions(handlers.StopSystem, mine)
type Handlers struct {
	// StopSystem handles platform.StopWindowSystemEvent: it schedules, on the
	// main thread, the stop of the system the plugin runs over, which closes
	// the windows still open and the connection to the display, after the
	// jobs of the handlers before it and of
	// platform.ReleaseNativeHandlesEvent's.
	StopSystem kernel.Sub[platform.StopWindowSystemEvent]
}
