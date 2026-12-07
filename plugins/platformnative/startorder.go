//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import (
	"errors"
	"fmt"
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// fifoGlobal and decorationGlobal are the interfaces of fifo-v1's and
// xdg-decoration's globals, which the start order looks for among those a
// compositor offers.
const (
	fifoGlobal       = "wp_fifo_manager_v1"
	decorationGlobal = "zxdg_decoration_manager_v1"
)

// linuxSession is what the plugin finds of a Linux session at start, which
// the start order picks X11 or Wayland by.
type linuxSession struct {
	// waylandDisplay and display are WAYLAND_DISPLAY and DISPLAY, empty where
	// unset.
	waylandDisplay, display string
	// compositorAnswered is whether a compositor answered at waylandDisplay,
	// and globals is the interface of each global it offered.
	compositorAnswered bool
	globals            []string
	// libdecorLoads is whether the system's libdecor-0.so.0 loaded.
	libdecorLoads bool
}

// startOrder answers the window system the plugin runs over in session: the
// one forced, unless forced is LinuxWindowSystemAuto, and otherwise
//
//  1. Wayland where WAYLAND_DISPLAY is set and its compositor answered,
//     offering fifo-v1, and either offering xdg-decoration or libdecor loads;
//  2. otherwise X11 where DISPLAY is set, XWayland included;
//  3. otherwise Wayland where its compositor answered.
//
// It answers an error, which fails the spawn, naming the window system forced
// where that one is missing, saying what is missing where neither exists,
// and naming forced where it is no LinuxWindowSystem's value.
func startOrder(session linuxSession, forced LinuxWindowSystem) (platform.WindowSystem, error) {
	wayland := session.waylandDisplay != "" && session.compositorAnswered
	x11 := session.display != ""
	switch forced {
	case LinuxWindowSystemAuto:
	case LinuxWindowSystemX11:
		if !x11 {
			return 0, errors.New("platformnative: Config.LinuxWindowSystem forces X11, which is missing: DISPLAY is not set")
		}
		return platform.WindowSystemX11, nil
	case LinuxWindowSystemWayland:
		if !wayland {
			return 0, fmt.Errorf("platformnative: Config.LinuxWindowSystem forces Wayland, which is missing: %s", session.waylandMissing())
		}
		return platform.WindowSystemWayland, nil
	default:
		return 0, fmt.Errorf("platformnative: Config.LinuxWindowSystem is %d, which names no window system", forced)
	}
	decorated := slices.Contains(session.globals, decorationGlobal) || session.libdecorLoads
	switch {
	case wayland && slices.Contains(session.globals, fifoGlobal) && decorated:
		return platform.WindowSystemWayland, nil
	case x11:
		return platform.WindowSystemX11, nil
	case wayland:
		return platform.WindowSystemWayland, nil
	}
	return 0, fmt.Errorf("platformnative: no window system: %s, and DISPLAY is not set", session.waylandMissing())
}

// waylandMissing answers why session has no Wayland: WAYLAND_DISPLAY unset,
// or no compositor answering at it.
func (session linuxSession) waylandMissing() string {
	if session.waylandDisplay == "" {
		return "WAYLAND_DISPLAY is not set"
	}
	return fmt.Sprintf("no compositor answered at WAYLAND_DISPLAY %q", session.waylandDisplay)
}
