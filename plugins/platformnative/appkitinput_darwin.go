//go:build amd64 || arm64

package platformnative

// appKitInput is the plugin's input.KeyboardMouseSocket on macOS. It reports
// nothing yet: every method of the socket is its unbuiltInput's, until macOS's
// input is built.
type appKitInput struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}
