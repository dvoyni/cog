//go:build linux && (amd64 || arm64) && !race

package platformnative

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/wayland"
)

// TestMakingAndDecodingPointerEventsAllocatesNothing makes the pointer
// crossing two windows, moving, a click held across a leave, and a
// diagonal turn of the wheel, as the driver does, fed to the dispatcher,
// then decodes them and collects the input source's changes, once warm:
// none of it allocates. What libwayland's callback through purego
// allocates is outside it, until purego#562 is released. The race
// detector's runtime allocates on its own, so it does not run under it. It
// skips where libwayland does not load.
func TestMakingAndDecodingPointerEventsAllocatesNothing(t *testing.T) {
	if err := wayland.Load(); err != nil {
		t.Skip(err)
	}
	p := NewPlugin()
	c := &p.native.wayland
	c.windows = []waylandWindow{{window: firstWindow, id: 1, surface: firstSurface}, {window: secondWindow, id: 2, surface: secondSurface}}
	source := waylandInput{plugin: p}
	changes := make([]input.Change, 0, 16)
	var reported int
	cycle := func() {
		MakeWaylandCross(p, firstWindow, true)
		MakeWaylandMotion(p, firstWindow, platform.Point{X: 30, Y: 40}, platform.Point{})
		MakeWaylandButton(p, firstWindow, input.KeyMouseLeft, true, platform.Point{X: 30, Y: 40})
		MakeWaylandWheel(p, firstWindow, platform.Point{X: 2.5, Y: -0.25}, platform.Point{X: 31, Y: 41})
		MakeWaylandCross(p, secondWindow, true)
		MakeWaylandCross(p, secondWindow, false)
		c.decode()
		changes = source.AppendChanges(changes[:0])
		reported = len(changes)
	}
	for range 8 {
		cycle()
	}

	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 9 {
		t.Errorf("a burst reported %d input changes, want 9: an enter, a move, a press, a move, a scroll, the release and the leave, and the second window's enter and leave", reported)
	}
	if allocations != 0 {
		t.Errorf("making and decoding a burst of pointer events allocated %v times once warm, want none", allocations)
	}
}
