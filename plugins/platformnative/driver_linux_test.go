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
	if system, err := platformnative.PickLinuxWindowSystem(); err == nil && system == platform.WindowSystemX11 {
		return x11Driver{&driver{}}
	}
	return waylandDriver{&driver{}}
}

// errNotOpen is what a method answers for a window not open.
var errNotOpen = errors.New("the window is not open")

// errInputMethodFound is what Text answers on X11 and Wayland alike where an
// IME answers on the bus, whose commits no client can make, made once, so
// that answering allocates nothing.
var errInputMethodFound = platformtest.Unsupported("an input method answers on the bus, whose commits no client can make")

// releaseMadeKeys does nothing: the keys the driver makes on X11 are sent
// to the plugin alone, holding none down on the server, and those it makes
// on Wayland are fed to the plugin that a test spawned, and go with it.
func releaseMadeKeys() {}
