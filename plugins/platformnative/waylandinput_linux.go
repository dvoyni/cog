//go:build amd64 || arm64

package platformnative

// waylandInput is the plugin's input.KeyboardMouseSocket on Wayland. It
// reports nothing yet: every method of the socket is its unbuiltInput's, until
// Wayland's input is built.
type waylandInput struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}
