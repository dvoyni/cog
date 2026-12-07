//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// TestPlatformSuite runs platformtest's suite against platformnative through
// the driver of the window system it runs over, which answers which tests
// the plugin cannot pass yet where that system is built in part.
func TestPlatformSuite(t *testing.T) {
	platformtest.Run(t, newDriver())
}

// driver runs platformtest's suite against platformnative: what only the
// system sends it makes, and what the system shows it reads, in the methods
// of its system's own file, driver_windows_test.go or driver_darwin_test.go,
// each answering Unsupported until that system makes or reads it. On Linux
// newDriver wraps it in X11's or Wayland's, by the start order, in
// driver_linux_test.go.
type driver struct {
	// plugin is the plugin Plugin last answered.
	plugin *platformnative.Plugin
}

// Plugin answers a new plugin, for a new test, which begins with the keys
// an earlier test made released.
func (d *driver) Plugin(mainWindow *platform.WindowEntry) (kernel.Plugin, any) {
	releaseMadeKeys()
	d.plugin = platformnative.NewPlugin()
	if mainWindow == nil {
		return d.plugin, nil
	}
	return d.plugin, &platformnative.Config{MainWindow: *mainWindow}
}

// WindowSystem answers the window system the plugin started on: on Linux the
// one its start order picked.
func (d *driver) WindowSystem() (platform.WindowSystem, error) {
	return platformnative.WindowSystem(d.plugin), nil
}
