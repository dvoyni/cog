//go:build (amd64 || arm64) && !race

package host

import (
	"testing"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// TestAPumpThroughTouchAndBackAllocatesNothing pushes a touch's records, a
// cancelled touch's and back's press and release, as the input thread
// pushes them, then pumps and collects the input source's changes, once
// warm: it allocates nothing. The race detector's runtime allocates on its
// own, so it does not run under it.
func TestAPumpThroughTouchAndBackAllocatesNothing(t *testing.T) {
	windows, source, _ := openAndroidWindow(t)
	changes := make([]input.Change, 0, 16)
	var reported int
	cycle := func() {
		pushTouch(platform.Point{X: 100, Y: 60}, platform.Point{X: 110, Y: 70}, platform.Point{X: 120, Y: 80})
		receivedRecords.Push(androidRecord{kind: androidRecordTouchDown, position: platform.Point{X: 40, Y: 20}})
		receivedRecords.Push(androidRecord{kind: androidRecordTouchCancel})
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack, pressed: true})
		receivedRecords.Push(androidRecord{kind: androidRecordKey, key: input.KeyBrowserBack})
		windows.Pump(nil)
		changes = source.AppendChanges(changes[:0])
		reported = len(changes)
	}
	for range 8 {
		cycle()
	}
	allocations := testing.AllocsPerRun(100, cycle)

	if reported != 11 {
		t.Errorf("a pump reported %d input changes, want 11", reported)
	}
	if allocations != 0 {
		t.Errorf("a pump through touch and back allocated %v times once warm, want none", allocations)
	}
}
