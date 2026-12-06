//go:build amd64 || arm64

package sdl3_test

import (
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
)

// errNoUnattendedSwitch is what switchLayout answers on macOS.
var errNoUnattendedSwitch = platformtest.Unsupported("macOS switches only to the user's own input sources, and reports a switch at the next key press")

// switchLayout answers errNoUnattendedSwitch: macOS's switches cannot be
// driven unattended.
func switchLayout(*sdl3.Plugin, platform.Window, bool) error { return errNoUnattendedSwitch }
