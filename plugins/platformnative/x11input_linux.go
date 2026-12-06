//go:build amd64 || arm64

package platformnative

// x11Input is the plugin's input.KeyboardMouseSocket on X11. It reports
// nothing yet: every method of the socket is its unbuiltInput's, until X11's
// input is built.
type x11Input struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}
