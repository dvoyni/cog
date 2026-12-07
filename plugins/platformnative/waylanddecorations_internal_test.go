//go:build linux && (amd64 || arm64)

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// TestAWaylandToplevelIsDecoratedServerSideWhereTheCompositorOffersXDGDecoration
// opens a window under a compositor offering xdg-decoration, as Sway and
// KWin do, and reads the decoration mode its configure gave it: the
// compositor's, as the window asked. Hidden and shown again, its new role
// is decorated alike, the old one's decoration destroyed before its
// toplevel without a protocol error. Where the compositor offers none, as
// weston and WSLg's, the window asks nothing of it, and the test skips.
func TestAWaylandToplevelIsDecoratedServerSideWhereTheCompositorOffersXDGDecoration(t *testing.T) {
	var c waylandConnection
	connectForTest(t, &c)
	var window platform.Window
	shown := platform.WindowEntry{Title: "platformnative decorated", Size: platform.Size{Width: 320, Height: 240}}
	hidden := shown
	hidden.Hidden = true
	if err := c.openWindow(window, shown); err != nil {
		t.Fatal(err)
	}
	if c.decorationManager == 0 {
		if decoration := c.windows[0].decoration; decoration != 0 {
			t.Errorf("the window has the decoration %#x where the compositor offers no xdg-decoration, want none", decoration)
		}
		t.Skip("the compositor offers no xdg-decoration")
	}

	for cycle := range 2 {
		opened := c.windows[0]
		if opened.decoration == 0 || opened.applied.decoration != wayland.DecorationModeServerSide {
			t.Errorf("shown %d times, the window has the decoration %#x configured in mode %d, want one in the server-side mode, %d", cycle+1, opened.decoration, opened.applied.decoration, wayland.DecorationModeServerSide)
		}
		if err := c.changeWindow(window, shown, hidden); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
		if decoration := c.windows[0].decoration; decoration != 0 {
			t.Errorf("the hidden window keeps the decoration %#x, want none", decoration)
		}
		if err := c.changeWindow(window, hidden, shown); err != nil {
			t.Fatal(err)
		}
		roundtripForTest(t, &c)
	}
}

// TestADecorationModeIsAppliedWithItsXDGSurfacesConfigure feeds a window
// decoration configures, as libwayland calls the dispatcher as the
// compositor sends them: each is kept, through the toplevel's configure
// after it, until the window's configure is applied, as its xdg_surface's
// acknowledges it.
func TestADecorationModeIsAppliedWithItsXDGSurfacesConfigure(t *testing.T) {
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	const decoration wayland.Proxy = 0x30
	c := waylandConnection{windows: []waylandWindow{{window: firstWindow, id: 1, surface: firstSurface, decoration: decoration}}}
	tag := makeWaylandTag(waylandDecorationTag, 1)

	for _, mode := range []uint32{wayland.DecorationModeClientSide, wayland.DecorationModeServerSide} {
		feed(&c, tag, decoration, wayland.ToplevelDecorationInterface, wayland.ToplevelDecorationConfigure, uint64(mode))
		c.windows[0].keepConfigure(320, 240, nil)
		if applied := c.windows[0].applied.decoration; applied == mode {
			t.Errorf("the decoration configure of mode %d was applied before the window's configure", mode)
		}
		c.applyConfigure(0)
		if applied := c.windows[0].applied.decoration; applied != mode {
			t.Errorf("the window's configure applied the decoration mode %d, want %d, the mode configured", applied, mode)
		}
	}
}
