//go:build linux && (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// TestDecodingALibdecorFramesConfigureAllocatesNothing buffers a window's
// libdecor frame configures, as libdecor's callback does, and decodes them,
// each resizing the window and committing its frame, once warm: none
// allocates. What libdecor's callback through purego allocates is outside
// it, until purego#562 is released. The race detector's runtime allocates
// on its own, so it does not run under it. It skips where libdecor does not
// make the toplevels.
func TestDecodingALibdecorFramesConfigureAllocatesNothing(t *testing.T) {
	var c waylandConnection
	connectThroughLibdecorForTest(t, &c)
	var window platform.Window
	if err := c.openWindow(window, platform.WindowEntry{Size: platform.Size{Width: 320, Height: 240}}); err != nil {
		t.Fatal(err)
	}
	opened := c.windows[0]
	tag := makeWaylandTag(waylandLibdecorFrameTag, opened.id)
	wide := false
	configure := func() {
		wide = !wide
		width := int32(320)
		if wide {
			width = 400
		}
		wayland.BufferLibdecorFrameConfigure(tag, opened.libdecorFrame, width, 240, 0)
		c.decode()
		c.changes = c.changes[:0]
	}
	for range 8 {
		configure()
	}

	allocations := testing.AllocsPerRun(100, configure)

	roundtripForTest(t, &c)
	if allocations != 0 {
		t.Errorf("decoding a libdecor frame's configure allocated %v times once warm, want none", allocations)
	}
}
