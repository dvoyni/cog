//go:build linux && (amd64 || arm64)

package wayland_test

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// libdecorCairoPlugin is the file of libdecor's Cairo plugin.
const libdecorCairoPlugin = "libdecor-cairo.so"

// TestALibdecorContextMadeOffTheMainThreadDrawsWithCairo makes libdecor's
// context on an OS thread other than the main one, where libdecor's GTK
// plugin refuses to load: libdecor loads its Cairo plugin. It skips where
// libdecor or its Cairo plugin is missing.
func TestALibdecorContextMadeOffTheMainThreadDrawsWithCairo(t *testing.T) {
	display := connect(t)
	if err := wayland.LoadLibdecor(); err != nil {
		t.Skip(err)
	}
	if !libdecorPluginInstalled(libdecorCairoPlugin) {
		t.Skip("libdecor's Cairo plugin is missing")
	}

	context := wayland.NewLibdecorContextOffMainThread(display)
	if context == 0 {
		t.Fatal("libdecor made no context")
	}
	roundtrip(t, display)
	t.Cleanup(context.Unref)

	maps, err := os.ReadFile("/proc/self/maps")
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(maps), libdecorCairoPlugin) {
		t.Error("libdecor made off the main thread loaded no Cairo plugin")
	}
}

// libdecorPluginInstalled answers whether the plugin file named is in one
// of the directories libdecor loads its plugins from: those
// LIBDECOR_PLUGIN_DIR lists, or Debian's and Fedora's own.
func libdecorPluginInstalled(name string) bool {
	directories := filepath.SplitList(os.Getenv("LIBDECOR_PLUGIN_DIR"))
	if len(directories) == 0 {
		directories = []string{"/usr/lib/x86_64-linux-gnu/libdecor/plugins-1", "/usr/lib/aarch64-linux-gnu/libdecor/plugins-1", "/usr/lib64/libdecor/plugins-1"}
	}
	for _, directory := range directories {
		if _, err := os.Stat(filepath.Join(directory, name)); err == nil {
			return true
		}
	}
	return false
}
