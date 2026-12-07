//go:build (windows || linux || darwin) && (amd64 || arm64)

package platformnative

import (
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// The globals each compositor offers that the start order reads, beside the
// core ones every compositor offers, as the Wayland research lists them:
// Mutter (GNOME 48 and later) offers fifo-v1 alone, KWin both, Sway
// xdg-decoration alone, Weston fifo-v1 alone, and WSLg neither.
var (
	coreGlobals = []string{"wl_compositor", "wl_shm", "wl_seat", "wl_output", "xdg_wm_base"}
	mutter      = slices.Concat(coreGlobals, []string{"wp_fifo_manager_v1", "wp_fractional_scale_manager_v1"})
	kwin        = slices.Concat(coreGlobals, []string{"wp_fifo_manager_v1", "zxdg_decoration_manager_v1"})
	sway        = slices.Concat(coreGlobals, []string{"zxdg_decoration_manager_v1"})
	weston      = slices.Concat(coreGlobals, []string{"wp_fifo_manager_v1"})
	wslg        = coreGlobals
)

// session answers a session whose compositor at wayland-0 answered offering
// globals, DISPLAY set to :0 when x11 is true, and libdecor loading when
// libdecor is true.
func session(globals []string, libdecor, x11 bool) linuxSession {
	s := linuxSession{waylandDisplay: "wayland-0", compositorAnswered: true, globals: globals, libdecorLoads: libdecor}
	if x11 {
		s.display = ":0"
	}
	return s
}

func TestTheStartOrderPicksWaylandWithFifoAndDecorationsElseX11ElseWhicheverExists(t *testing.T) {
	for _, test := range []struct {
		name    string
		session linuxSession
		want    platform.WindowSystem
	}{
		{"KWin offers fifo-v1 and xdg-decoration", session(kwin, false, true), platform.WindowSystemWayland},
		{"Mutter offers fifo-v1, and libdecor loads", session(mutter, true, true), platform.WindowSystemWayland},
		{"Weston offers fifo-v1, and libdecor loads", session(weston, true, true), platform.WindowSystemWayland},
		{"Mutter offers fifo-v1, and libdecor is missing", session(mutter, false, true), platform.WindowSystemX11},
		{"Weston offers fifo-v1, and libdecor is missing", session(weston, false, true), platform.WindowSystemX11},
		{"Sway offers no fifo-v1", session(sway, true, true), platform.WindowSystemX11},
		{"WSLg offers neither", session(wslg, true, true), platform.WindowSystemX11},
		{"no compositor answers at WAYLAND_DISPLAY", linuxSession{waylandDisplay: "wayland-0", display: ":0"}, platform.WindowSystemX11},
		{"WAYLAND_DISPLAY is not set", linuxSession{display: ":0"}, platform.WindowSystemX11},
		{"WSLg offers neither, and DISPLAY is not set", session(wslg, false, false), platform.WindowSystemWayland},
		{"Sway offers no fifo-v1, and DISPLAY is not set", session(sway, false, false), platform.WindowSystemWayland},
		{"Mutter offers fifo-v1, libdecor is missing and DISPLAY is not set", session(mutter, false, false), platform.WindowSystemWayland},
	} {
		t.Run(test.name, func(t *testing.T) {
			got, err := startOrder(test.session, LinuxWindowSystemAuto)
			if err != nil || got != test.want {
				t.Errorf("startOrder answered %v, %v, want %v", got, err, test.want)
			}
		})
	}
}

func TestAForcedWindowSystemIsPickedWhereverItExists(t *testing.T) {
	for _, test := range []struct {
		name    string
		session linuxSession
		forced  LinuxWindowSystem
		want    platform.WindowSystem
	}{
		{"X11 under KWin", session(kwin, true, true), LinuxWindowSystemX11, platform.WindowSystemX11},
		{"X11 with no Wayland", linuxSession{display: ":0"}, LinuxWindowSystemX11, platform.WindowSystemX11},
		{"Wayland under WSLg", session(wslg, false, true), LinuxWindowSystemWayland, platform.WindowSystemWayland},
		{"Wayland under Mutter, libdecor missing", session(mutter, false, true), LinuxWindowSystemWayland, platform.WindowSystemWayland},
	} {
		t.Run(test.name, func(t *testing.T) {
			got, err := startOrder(test.session, test.forced)
			if err != nil || got != test.want {
				t.Errorf("startOrder answered %v, %v, want %v", got, err, test.want)
			}
		})
	}
}

func TestAMissingWindowSystemFailsNamingIt(t *testing.T) {
	for _, test := range []struct {
		name    string
		session linuxSession
		forced  LinuxWindowSystem
		want    []string
	}{
		{"X11 forced, DISPLAY not set", session(kwin, true, false), LinuxWindowSystemX11, []string{"X11", "DISPLAY"}},
		{"Wayland forced, WAYLAND_DISPLAY not set", linuxSession{display: ":0"}, LinuxWindowSystemWayland, []string{"Wayland", "WAYLAND_DISPLAY is not set"}},
		{"Wayland forced, no compositor answering", linuxSession{waylandDisplay: "wayland-1", display: ":0"}, LinuxWindowSystemWayland, []string{"Wayland", `"wayland-1"`}},
		{"neither set", linuxSession{}, LinuxWindowSystemAuto, []string{"WAYLAND_DISPLAY", "DISPLAY"}},
		{"no compositor answering, DISPLAY not set", linuxSession{waylandDisplay: "wayland-1"}, LinuxWindowSystemAuto, []string{`"wayland-1"`, "DISPLAY"}},
		{"a value naming no window system", session(kwin, true, true), LinuxWindowSystemWayland + 1, []string{"LinuxWindowSystem", "3"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			got, err := startOrder(test.session, test.forced)
			if err == nil {
				t.Fatalf("startOrder answered %v, want an error", got)
			}
			for _, want := range test.want {
				if !strings.Contains(err.Error(), want) {
					t.Errorf("startOrder answered %q, want it to name %s", err, want)
				}
			}
		})
	}
}
