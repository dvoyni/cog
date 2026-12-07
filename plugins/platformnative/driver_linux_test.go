//go:build amd64 || arm64

package platformnative_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
)

// newDriver answers the driver of the window system the start order picks
// in this session, unforced, as the plugin spawned picks it: x11Driver's
// (driverx11_linux_test.go) where it picks X11, and otherwise
// waylandDriver's (driverwayland_linux_test.go), also where it picks none,
// which the suite skips as it finds no display. Each makes and reads what
// its system sends and shows, beside the driver's Plugin and WindowSystem.
func newDriver() platformtest.Driver {
	if pickedX11() {
		return x11Driver{&driver{}}
	}
	return waylandDriver{&driver{}}
}

// pickedX11 answers whether the start order picks X11 in this session.
func pickedX11() bool {
	system, err := platformnative.PickLinuxWindowSystem()
	return err == nil && system == platform.WindowSystemX11
}

// errNotOpen is what a method answers for a window not open.
var errNotOpen = errors.New("the window is not open")

// releaseMadeKeys releases what the driver of the window system the start
// order picks left held of the keys it made: releaseMadeX11Keys' or
// releaseMadeWaylandKeys'.
func releaseMadeKeys() {
	if pickedX11() {
		releaseMadeX11Keys()
		return
	}
	releaseMadeWaylandKeys()
}
