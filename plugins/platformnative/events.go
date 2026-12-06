//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

// startEvent is the plugin's own event, published once by Start, whose
// handler starts the system on the main thread.
type startEvent struct{}

// stopEvent is the plugin's own event, published once by Stop, whose handler
// stops the system on the main thread.
type stopEvent struct{}
