//go:build amd64 || arm64

package platformnative

// win32Windows is the plugin's platform.WindowsSocket on Windows. It opens no
// window yet: every method of the socket is its unbuiltWindows', until
// Windows's windows are built.
type win32Windows struct {
	unbuiltWindows
	// plugin holds what the window system shares with the input source.
	plugin *Plugin
}
