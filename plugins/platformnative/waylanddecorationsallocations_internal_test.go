//go:build linux && (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// TestDecodingADecorationConfigureAllocatesNothing feeds a window's
// decoration configure to the dispatcher and decodes it, once warm: neither
// allocates. What libwayland's callback through purego allocates is outside
// it, until purego#562 is released. The race detector's runtime allocates
// on its own, so it does not run under it. It skips where libwayland does
// not load.
func TestDecodingADecorationConfigureAllocatesNothing(t *testing.T) {
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	const decoration wayland.Proxy = 0x30
	c := waylandConnection{windows: []waylandWindow{{window: firstWindow, id: 1, surface: firstSurface, decoration: decoration}}}
	tag := makeWaylandTag(waylandDecorationTag, 1)
	configure := func() {
		feed(&c, tag, decoration, wayland.ToplevelDecorationInterface, wayland.ToplevelDecorationConfigure, wayland.DecorationModeServerSide)
	}
	for range 8 {
		configure()
	}

	allocations := testing.AllocsPerRun(100, configure)

	if c.windows[0].configuring.decoration != wayland.DecorationModeServerSide {
		t.Errorf("the decoration configure kept the mode %d, want %d", c.windows[0].configuring.decoration, wayland.DecorationModeServerSide)
	}
	if allocations != 0 {
		t.Errorf("decoding a decoration configure allocated %v times once warm, want none", allocations)
	}
}
