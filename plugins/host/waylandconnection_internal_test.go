//go:build linux && !android && (amd64 || arm64)

package host

import (
	"os"
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/host/internal/wayland"
	"github.com/dvoyni/cog/plugins/platform"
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
// connection with a protocol error, a bind of a global the compositor never
// offered, which libwayland's server refuses under every compositor, and
// waits for the compositor's answer: the next read reports the window
// closed, and the plugin holds no connection after.
func TestAWaylandConnectionThatBreaksReportsEveryWindowClosed(t *testing.T) {
	skipWithoutWayland(t)
	var connection waylandConnection
	if err := connection.connect(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(connection.disconnect)
	var window platform.Window
	if err := connection.openWindow(window, platform.WindowEntry{Title: "host test", Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	connection.changes = connection.changes[:0]

	wayland.Bind(connection.registry, 0x7FFFFFFF, wayland.CompositorInterface, 1)
	if err := connection.display.Roundtrip(); err == nil {
		t.Fatal("the compositor took a bind of a global it never offered")
	}
	connection.read()

	if want := []platform.WindowChange{{Kind: platform.WindowChangeClosed, Window: window}}; !slices.Equal(connection.changes, want) {
		t.Errorf("the broken connection reported %v, want %v", connection.changes, want)
	}
	if connection.display != 0 {
		t.Error("the plugin holds the broken connection still")
	}
}

// TestAWaylandWindowTakesTheIconWithoutAProtocolError connects with an icon
// of two sizes, where the compositor offers xdg-toplevel-icon, and shows a
// window, hides it and shows it again: the icon holds a buffer of each size,
// and the compositor takes every request.
func TestAWaylandWindowTakesTheIconWithoutAProtocolError(t *testing.T) {
	c := waylandConnection{icons: []windowIcon{makeTestWindowIcon(16), makeTestWindowIcon(32)}}
	connectForTest(t, &c)
	if c.iconManager == 0 {
		t.Skip("the compositor offers no xdg-toplevel-icon")
	}
	if c.toplevelIcon == 0 || len(c.iconBuffers) != 2 {
		t.Fatalf("the icon is %#x, of %d buffers, want an icon of 2", c.toplevelIcon, len(c.iconBuffers))
	}
	var window platform.Window
	shown := platform.WindowEntry{Title: "host icon", Size: platform.Size{Width: 320, Height: 240}}
	hidden := shown
	hidden.Hidden = true
	if err := c.openWindow(window, shown); err != nil {
		t.Fatal(err)
	}
	roundtripForTest(t, &c)
	if err := c.changeWindow(window, shown, hidden); err != nil {
		t.Fatal(err)
	}
	if err := c.changeWindow(window, hidden, shown); err != nil {
		t.Fatal(err)
	}
	roundtripForTest(t, &c)
}
