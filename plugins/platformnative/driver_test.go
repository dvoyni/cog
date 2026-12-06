//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// TestPlatformSuite runs platformtest's suite against platformnative, unless
// the windows of the window system it runs over are not built yet: every
// test of the suite but one opens a window before it calls the driver, so a
// driver answering Unsupported cannot skip it, and it would fail at the open
// instead. Where they are built in part, the driver answers which tests the
// plugin cannot pass yet.
func TestPlatformSuite(t *testing.T) {
	if unbuiltWindows != "" {
		t.Skip(unbuiltWindows)
	}
	platformtest.Run(t, &driver{})
}

// driver runs platformtest's suite against platformnative: what only the
// system sends it makes, and what the system shows it reads, in the methods
// of its system's own file, driver_windows_test.go, driver_darwin_test.go or
// driver_linux_test.go, each answering Unsupported until that system makes
// or reads it.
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
