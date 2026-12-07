//go:build linux && (amd64 || arm64)

package platformnative

import (
	"os"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// skipWithoutWayland skips the test where WAYLAND_DISPLAY is not set.
func skipWithoutWayland(t *testing.T) {
	t.Helper()
	if os.Getenv("WAYLAND_DISPLAY") == "" {
		t.Skip("WAYLAND_DISPLAY is not set")
	}
}

func TestTheProbeFindsTheCompositorAndTheGlobalsItOffers(t *testing.T) {
	skipWithoutWayland(t)

	session := probeSession()

	if !session.compositorAnswered || !slices.Contains(session.globals, "wl_compositor") || !slices.Contains(session.globals, "xdg_wm_base") {
		t.Errorf("the probe found a compositor %v offering %v, want one offering wl_compositor and xdg_wm_base", session.compositorAnswered, session.globals)
	}
}

// TestTheProbeFindsWhetherLibdecorLoadsWhereTheCompositorDrawsNoDecorations
// checks that the start order is told libdecor loads where the compositor
// offers no xdg-decoration and the system's libdecor loads, and is told it
// does not where the compositor offers xdg-decoration, whose decorations
// need no libdecor.
func TestTheProbeFindsWhetherLibdecorLoadsWhereTheCompositorDrawsNoDecorations(t *testing.T) {
	skipWithoutWayland(t)

	session := probeSession()

	want := !slices.Contains(session.globals, decorationGlobal) && wayland.LoadLibdecor() == nil
	if session.libdecorLoads != want {
		t.Errorf("the probe found libdecor loading %v under a compositor offering %v, want %v", session.libdecorLoads, session.globals, want)
	}
}

// TestAWaylandConnectionThatBreaksReportsEveryWindowClosed breaks the
// connection with a protocol error, an acknowledgement of a configure the
// compositor never sent, and waits for the compositor's answer: the next
// read reports the window closed, and the plugin holds no connection after.
func TestAWaylandConnectionThatBreaksReportsEveryWindowClosed(t *testing.T) {
	skipWithoutWayland(t)
	var connection waylandConnection
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	var window platform.Window
	if err := connection.openWindow(window, platform.WindowEntry{Title: "platformnative test", Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	connection.changes = connection.changes[:0]

	xdgSurface := connection.windows[0].xdgSurface
	if frame := connection.windows[0].libdecorFrame; frame != 0 {
		xdgSurface = frame.XDGSurface()
	}
	wayland.AckConfigure(xdgSurface, 0x7FFFFFFF)
	if err := connection.display.Roundtrip(); err == nil {
		t.Fatal("the compositor took an acknowledgement of a configure it never sent")
	}
	connection.read()

	if want := []platform.WindowChange{{Kind: platform.WindowChangeClosed, Window: window}}; !slices.Equal(connection.changes, want) {
		t.Errorf("the broken connection reported %v, want %v", connection.changes, want)
	}
	if connection.display != 0 {
		t.Error("the plugin holds the broken connection still")
	}
}
