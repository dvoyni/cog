package storefront_test

import (
	"errors"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/storefront"
)

// The upload failed warning, as the harness keeps it: its message, then its
// args.
const uploadFailedWarning = "storefront: upload failed [err fake: the upload failed]"

func TestChangesGoUpTogetherTheFirstAtOnceAndAtMostOnceAnInterval(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{}
	spawn(t, h, backend, &storefront.Config{StoreInterval: 5 * time.Second})
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_FIRST") })
	h.pump(time.Millisecond)
	wantCalls(t, backend, "UnlockAchievement ACH_FIRST", "Update", "Store")
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_WINS", 1)
	})
	h.pump(2 * time.Second)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.SetStat("STAT_WINS", 2) })
	h.pump(2 * time.Second)
	wantCalls(t, backend,
		"UnlockAchievement ACH_FIRST", "Update", "Store",
		"UnlockAchievement ACH_WIN", "SetStat STAT_WINS 1", "Update", "SetStat STAT_WINS 2", "Update")
	h.pump(time.Second - time.Millisecond)
	h.pump(time.Millisecond)
	wantCalls(t, backend,
		"UnlockAchievement ACH_FIRST", "Update", "Store",
		"UnlockAchievement ACH_WIN", "SetStat STAT_WINS 1", "Update", "SetStat STAT_WINS 2", "Update", "Update", "Update", "Store")
}

func TestNothingPendingUploadsNothing(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{}
	spawn(t, h, backend, nil)
	h.pump(time.Hour)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") })
	h.pump(0)
	h.pump(time.Hour)
	wantCalls(t, backend, "Update", "UnlockAchievement ACH_WIN", "Update", "Store", "Update")
}

func TestAFailedUploadStaysPendingGoesUpAtTheNextIntervalAndIsWarnedOfOnce(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{failedStoreCount: 2}
	spawn(t, h, backend, &storefront.Config{StoreInterval: 5 * time.Second})
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") })
	h.pump(0)
	h.pump(4 * time.Second)
	h.pump(time.Second)
	h.pump(5 * time.Second)
	h.pump(5 * time.Second)
	wantCalls(t, backend, "UnlockAchievement ACH_WIN", "Update", "Store", "Update", "Update", "Store", "Update", "Store", "Update")
	if got := h.loggedWarnings(); !slices.Equal(got, []string{uploadFailedWarning}) {
		t.Fatalf("two failed uploads warned %q, want %q once", got, uploadFailedWarning)
	}
	if logged := h.loggedErrors(); len(logged) != 0 {
		t.Fatalf("failed uploads logged the errors %q, want only a warning", logged)
	}
}

func TestARefusedNameMarksNothingPending(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{refusedNames: []string{"ACH_TYPO", "STAT_TYPO"}}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("ACH_TYPO")
		writable.SetStat("STAT_TYPO", 1)
	})
	h.pump(time.Hour)
	wantCalls(t, backend, "UnlockAchievement ACH_TYPO", "SetStat STAT_TYPO 1", "Update")
}

func TestWhatUpdateAnswersIsAWarningEachTime(t *testing.T) {
	h := &harness{}
	spawn(t, h, &fakeBackend{updateError: errors.New("fake: unreachable")}, nil)
	h.pump(time.Millisecond)
	h.pump(time.Millisecond)
	want := "storefront: the backend's update failed [err fake: unreachable]"
	if got := h.loggedWarnings(); !slices.Equal(got, []string{want, want}) {
		t.Fatalf("two pumps over a failing Update warned %q, want %q twice", got, want)
	}
}
