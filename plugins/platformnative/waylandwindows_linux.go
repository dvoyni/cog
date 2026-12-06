//go:build amd64 || arm64

package platformnative

// waylandWindows is the plugin's platform.WindowsSocket on Wayland. It opens
// no window yet: every method of the socket is its unbuiltWindows', until
// Wayland's windows are built.
type waylandWindows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}
