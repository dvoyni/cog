//go:build amd64 || arm64

package platformnative

// win32Input is the plugin's input.KeyboardMouseSocket on Windows. It reports
// nothing yet: every method of the socket is its unbuiltInput's, until
// Windows's input is built.
type win32Input struct {
	unbuiltInput
	// plugin holds what the input source shares with the window system.
	plugin *Plugin
}
