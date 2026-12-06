//go:build amd64 || arm64

package platformnative

// x11Windows is the plugin's platform.WindowsSocket on X11. It opens no window
// yet: every method of the socket is its unbuiltWindows', until X11's windows
// are built.
type x11Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}
