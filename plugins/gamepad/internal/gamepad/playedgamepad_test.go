// Added for cog: this file is not the vendored code's.

//go:build windows || linux && !android

package gamepad

import "testing"

// PlayedGamepad is a gamepad whose device the test plays, below the native code
// that reads it.
type PlayedGamepad struct {
	Name string
	// Play makes it the one gamepad connected, until the test ends, and answers
	// what presses and releases its bottom right button, nil when it plays none.
	Play func(t *testing.T) (press func(pressed bool))
}

// connectAlone makes the gamepad read through native the one connected, its
// layer's, until the test ends.
func connectAlone(t *testing.T, layer nativeGamepads, sdlID string, native nativeGamepad) {
	t.Helper()
	initedBefore := theGamepads.inited
	gamepadsBefore := theGamepads.gamepads
	layerBefore := theGamepads.native
	t.Cleanup(func() {
		theGamepads.inited = initedBefore
		theGamepads.gamepads = gamepadsBefore
		theGamepads.native = layerBefore
	})
	theGamepads.inited = true
	theGamepads.gamepads = nil
	theGamepads.native = layer
	theGamepads.add("Played", sdlID).native = native
}
