//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3

// startEvent is the plugin's own event, published once by Start, whose
// handler starts SDL's video on the main thread.
type startEvent struct{}
