//go:build amd64 || arm64

package platformnative

// appKitWindows is the plugin's platform.WindowsSocket on macOS. It opens no
// window yet: every method of the socket is its unbuiltWindows', until macOS's
// windows are built.
type appKitWindows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}
