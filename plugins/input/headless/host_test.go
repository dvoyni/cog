//go:build (windows || linux || darwin) && (amd64 || arm64)

package headless_test

import (
	"fmt"
	"os"
	"runtime"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestListingHostBesideThePluginPanicsNamingBoth(t *testing.T) {
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		t.Skip("no display: host finds no window system to bind")
	}
	for _, test := range []struct {
		name          string
		first, second kernel.Plugin
	}{
		{"host first", host.NewPlugin(), headless.NewPlugin()},
		{"the plugin first", headless.NewPlugin(), host.NewPlugin()},
	} {
		t.Run(test.name, func(t *testing.T) {
			supervisor := kernel.NewSupervisor(nil)
			t.Cleanup(supervisor.Terminate)
			defer func() {
				want := fmt.Sprintf(`plugin %q binding input.KeyboardMouseSocket panicked: the socket is already bound, by %q`, test.second.Name(), test.first.Name())
				if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), want) {
					t.Fatalf("Spawn panicked with %v, want a panic saying %q", recovered, want)
				}
			}()
			supervisor.Spawn(nil, 1, platform.NewPlugin(), input.NewPlugin(), test.first, test.second)
		})
	}
}
