//go:build (amd64 || arm64) && !race

package host

import (
	"testing"

	"github.com/dvoyni/cog/plugins/platform"
)

// TestAPumpThroughTurnsAllocatesNothing pushes a quarter turn's records, a
// half turn's and a quarter turn's back, as Java's main thread pushes them,
// pumping after each, once warm: it allocates nothing. The race detector's
// runtime allocates on its own, so it does not run under it.
func TestAPumpThroughTurnsAllocatesNothing(t *testing.T) {
	windows, _ := openTurningWindow(t)
	changes := make([]platform.WindowChange, 0, 16)
	var reported int
	cycle := func() {
		pushOrientation(platform.OrientationFlagLandscape, false)
		pushCutout(pixelInsets{left: 20}, 400, 200)
		pushFramebuffer(400, 200)
		changes = windows.Pump(changes[:0])
		reported = len(changes)
		pushOrientation(platform.OrientationFlagLandscape, true)
		pushCutout(pixelInsets{right: 20}, 400, 200)
		changes = windows.Pump(changes[:0])
		reported += len(changes)
		pushOrientation(platform.OrientationFlagPortrait, false)
		pushCutout(pixelInsets{top: 20}, 200, 400)
		pushFramebuffer(200, 400)
		changes = windows.Pump(changes[:0])
		reported += len(changes)
	}
	for range 8 {
		cycle()
	}
	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 8 {
		t.Errorf("three turns reported %d window changes, want 8", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through turns allocated %v times once warm, want none", allocations)
	}
}
