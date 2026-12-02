package storefront_test

import (
	"fmt"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/storefront"
)

// The tests in this file are storefront's concurrency tests: run under
// go test -race, each fails once the guard its comment names is taken away.
// The allocation gate's runs run under the detector too, counting nothing.

// concurrentRoundCount is how many rounds of reads, writes and pumps the
// concurrency test runs.
const concurrentRoundCount = 64

// concurrentRound is one round of the concurrency test: jobs of every kind,
// more of them than the kernel has workers, so that each kind meets the
// others.
var concurrentRound = roundEvent{readCount: 4, writeCount: 2, pumpCount: 2, delta: time.Millisecond}

// Jobs reading, unlocking and pumping at once, none ordered against another,
// are ordered by the Storefront's locks: the backend gets every unlock and
// stat in the order the writes made them, no call of it begins beside another
// but Language and PlayerName beside each other, and Close is its last. Run
// under -race, it fails with Tasks.Pump holding the Storefront under
// kernel.Read rather than kernel.Write.
func TestJobsReadingUnlockingAndPumpingAtOnceAreOrderedByTheLocks(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{language: "en", playerName: "Ada"}
	spawn(t, h, backend, &storefront.Config{StoreInterval: concurrentRound.delta})
	read := func(resource storefront.Storefront) {
		if language, playerName := resource.Language(), resource.PlayerName(); language != "en" || playerName != "Ada" {
			t.Errorf("a read answered %q and %q, want \"en\" and \"Ada\"", language, playerName)
		}
	}
	// wins is the stat the writes set, counted under the write lock.
	var wins int32
	write := func(writable storefront.WriteStorefront) {
		wins++
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_WINS", wins)
		writable.ShowStorePage(480)
	}
	for range concurrentRoundCount {
		h.runRound(concurrentRound, read, write)
	}
	h.destroy()

	if overlaps := backend.overlaps(); len(overlaps) != 0 {
		t.Errorf("the backend's %q began beside calls they may not run with", overlaps)
	}
	calls := backend.calls()
	var stats, wantStats []string
	for _, call := range calls {
		if strings.HasPrefix(call, "SetStat") {
			stats = append(stats, call)
		}
	}
	for value := range concurrentRoundCount * concurrentRound.writeCount {
		wantStats = append(wantStats, fmt.Sprintf("SetStat STAT_WINS %d", value+1))
	}
	if !slices.Equal(stats, wantStats) {
		t.Errorf("the backend's stats are %q, want %q", stats, wantStats)
	}
	if last := calls[len(calls)-1]; last != "Close" {
		t.Errorf("the backend's last call is %q, want \"Close\"", last)
	}
}
