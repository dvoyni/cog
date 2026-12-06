//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative_test

import (
	"flag"
	"maps"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// TestPlatformSuite runs platformtest's suite against platformnative, unless
// this system's windows are not built yet: every test of the suite but one
// opens a window before it calls the driver, so a driver answering
// Unsupported cannot skip it, and it would fail at the open instead. The
// suite's tests unbuiltSuiteTests names are skipped, as TestMain set them.
func TestPlatformSuite(t *testing.T) {
	if unbuiltWindows != "" {
		t.Skip(unbuiltWindows)
	}
	for _, name := range slices.Sorted(maps.Keys(unbuiltSuiteTests)) {
		t.Logf("%s is skipped until %s builds it", name, unbuiltSuiteTests[name])
	}
	platformtest.Run(t, &driver{})
}

// skipUnbuiltSuiteTests has go test skip the suite's tests unbuiltSuiteTests
// names, beside those its -skip flag names: a suite test that changes a
// window, or asks for its monitor or cursor, would fail rather than skip
// before the system builds that, since it calls the driver after, or never.
// TestMain calls it before the tests run.
func skipUnbuiltSuiteTests() {
	if len(unbuiltSuiteTests) == 0 {
		return
	}
	flag.Parse()
	skipped := "^TestPlatformSuite$/^(" + strings.Join(slices.Sorted(maps.Keys(unbuiltSuiteTests)), "|") + ")$"
	if asked := flag.Lookup("test.skip").Value.String(); asked != "" {
		skipped = asked + "|" + skipped
	}
	if err := flag.Set("test.skip", skipped); err != nil {
		panic(err)
	}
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

func (d *driver) Plugin(mainWindow *platform.WindowEntry) (kernel.Plugin, any) {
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
