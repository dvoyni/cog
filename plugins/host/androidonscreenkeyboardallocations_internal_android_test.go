//go:build (amd64 || arm64) && !race

package host

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
)

// TestAnEditThroughThePumpAllocatesNothing records an edit of the hidden
// field, as its native does, then pumps and collects the input source's
// changes, once warm: it allocates nothing. The race detector's runtime
// allocates on its own, so it does not run under it.
func TestAnEditThroughThePumpAllocatesNothing(t *testing.T) {
	windows, source, _ := openAndroidWindow(t)
	inserted := []byte("hé😀")
	changes := make([]input.Change, 0, 16)
	var reported int
	cycle := func() {
		recordTextEdit(1, inserted)
		windows.Pump(nil)
		changes = source.AppendChanges(changes[:0])
		reported = len(changes)
	}
	for range 8 {
		cycle()
	}
	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 5 {
		t.Errorf("a pump reported %d input changes, want 5", reported)
	}
	if allocations != 0 {
		t.Errorf("an edit through the pump allocated %v times once warm, want none", allocations)
	}
}
