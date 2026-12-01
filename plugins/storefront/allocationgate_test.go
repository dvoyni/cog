package storefront_test

import (
	"fmt"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/storefront"
)

// gateWarmRunCount is how many runs the gate makes before it measures, for
// the kernel's pools to grow to what a run needs.
const gateWarmRunCount = 8

// gateMeasuredRunCount is how many runs the gate measures, besides
// AllocsPerRun's own warm-up run: its count a run is rounded down, so fewer
// allocations than this over them all, made by the runtime or the test
// framework meanwhile, count none.
const gateMeasuredRunCount = 100

// gateRunCount is how many runs a gate test makes in all: the warm ones, the
// measured ones and AllocsPerRun's own warm-up run.
const gateRunCount = gateWarmRunCount + gateMeasuredRunCount + 1

// gateCallRoom is the room the gate's fake backend is given for its calls,
// three a run at most, so that recording them allocates nothing.
const gateCallRoom = 3 * gateRunCount

// gateStoreInterval is the interval the gate's storefront uploads at, and
// what its pump is given each run, so that every pump uploads.
const gateStoreInterval = time.Second

// spawnGate answers a harness over a fake backend with room for the gate's
// calls, its storefront uploading every gateStoreInterval.
func spawnGate(t *testing.T) (*harness, *fakeBackend) {
	t.Helper()
	h := &harness{}
	backend := &fakeBackend{callList: make([]fakeCall, 0, gateCallRoom)}
	spawn(t, h, backend, &storefront.Config{StoreInterval: gateStoreInterval})
	return h, backend
}

// measureRunAllocations runs run gateWarmRunCount times, and answers how many
// times it allocates after them.
func measureRunAllocations(run func()) float64 {
	for range gateWarmRunCount {
		run()
	}
	return testing.AllocsPerRun(gateMeasuredRunCount, run)
}

// A steady pump allocates nothing: each run unlocks an achievement and pumps
// the whole interval, so every pump gives the backend its turn and uploads.
// Under the race detector, whose runtime allocates on its own, it runs and
// checks no count.
func TestASteadyPumpAllocatesNothing(t *testing.T) {
	h, backend := spawnGate(t)
	unlock := func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") }
	allocations := measureRunAllocations(func() {
		h.runWrite(unlock)
		h.pump(gateStoreInterval)
	})
	if allocations != 0 && !raceEnabled {
		t.Errorf("a steady pump allocated %v times a run, want none", allocations)
	}
	wantCalls(t, backend, slices.Repeat([]string{"UnlockAchievement ACH_WIN", "Update", "Store"}, gateRunCount)...)
}

// Repeated unlocks and stats allocate nothing: each run unlocks an
// achievement and sets a stat to the next value. Under the race detector it
// runs and checks no count.
func TestRepeatedUnlocksAndStatsAllocateNothing(t *testing.T) {
	h, backend := spawnGate(t)
	var wins int32
	unlockAndSet := func(writable storefront.WriteStorefront) {
		wins++
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_WINS", wins)
	}
	allocations := measureRunAllocations(func() { h.runWrite(unlockAndSet) })
	if allocations != 0 && !raceEnabled {
		t.Errorf("an unlock and a stat allocated %v times a run, want none", allocations)
	}
	var want []string
	for value := range gateRunCount {
		want = append(want, "UnlockAchievement ACH_WIN", fmt.Sprintf("SetStat STAT_WINS %d", value+1))
	}
	wantCalls(t, backend, want...)
}
