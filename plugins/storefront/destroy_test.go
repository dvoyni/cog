package storefront_test

import (
	"errors"
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/storefront"
)

func TestWhatIsPendingGoesUpOnceWhateverTheIntervalAndThenTheBackendCloses(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{}
	spawn(t, h, backend, &storefront.Config{StoreInterval: 5 * time.Second})
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_FIRST") })
	h.pump(0)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.SetStat("STAT_WINS", 1) })
	h.pump(time.Second)
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_FIRST", "Update", "Store", "SetStat STAT_WINS 1", "Update", "Store", "Close")
}

func TestNothingPendingAtDestroyUploadsNothing(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") })
	h.pump(0)
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_WIN", "Update", "Store", "Close")
}

func TestAnUnlockFromAGamesStopIsInTheLastUpload(t *testing.T) {
	h := &harness{writingAtStop: true}
	h.write = func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_STOP") }
	backend := &fakeBackend{}
	spawn(t, h, backend, nil)
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_STOP", "Store", "Close")
}

func TestAnUnlockFromABeatAfterStorefrontsStopIsInTheLastUpload(t *testing.T) {
	h := &harness{}
	h.write = func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_LATE") }
	backend := &fakeBackend{}
	spawn(t, h, backend, nil, &precedingPlugin{writingAtStop: true})
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_LATE", "Store", "Close")
}

func TestASpawnFailingBeforeStorefrontsStartMakesNoCallToTheBackend(t *testing.T) {
	t.Run("a Start before storefront's fails", func(t *testing.T) {
		backend := &fakeBackend{}
		if err := trySpawn(t, &harness{}, backend, nil, &precedingPlugin{startError: errors.New("fake: no start")}); err == nil {
			t.Fatal("the spawn succeeded, want it to fail")
		}
		wantCalls(t, backend)
	})
	t.Run("an Init after storefront's fails", func(t *testing.T) {
		backend := &fakeBackend{}
		if err := trySpawn(t, &harness{initError: errors.New("fake: no init")}, backend, nil); err == nil {
			t.Fatal("the spawn succeeded, want it to fail")
		}
		wantCalls(t, backend)
	})
}

func TestAFailedLastUploadIsWarnedOfAndDestroyAnswersNil(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{failedStoreCount: 1}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") })
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_WIN", "Store", "Close")
	if got := h.loggedWarnings(); !slices.Equal(got, []string{uploadFailedWarning}) {
		t.Fatalf("a failed last upload warned %q, want %q", got, uploadFailedWarning)
	}
	if logged := h.loggedErrors(); len(logged) != 0 {
		t.Fatalf("a failed last upload logged the errors %q, want Destroy to answer nil", logged)
	}
}

// The last upload warns under the pump's key, so a storefront that failed an
// upload earlier is not warned of again.
func TestAFailedLastUploadAfterAFailedPumpIsWarnedOfOnce(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{failedStoreCount: 2}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) { writable.UnlockAchievement("ACH_WIN") })
	h.pump(0)
	h.destroy()
	wantCalls(t, backend, "UnlockAchievement ACH_WIN", "Update", "Store", "Store", "Close")
	if got := h.loggedWarnings(); !slices.Equal(got, []string{uploadFailedWarning}) {
		t.Fatalf("two failed uploads, the last at destroy, warned %q, want %q once", got, uploadFailedWarning)
	}
}

// precedingPlugin is a plugin listed before storefront, as metronome is: its
// Start answers startError, and its Stop, which runs after storefront's,
// publishes a writeEvent when writingAtStop is set, as a beat may still be
// published after storefront's Stop.
type precedingPlugin struct {
	startError    error
	writingAtStop bool
}

func (*precedingPlugin) Name() kernel.PluginName { return "preceding" }

func (*precedingPlugin) Dependencies() []kernel.PluginName { return nil }

func (*precedingPlugin) Init(*kernel.Configurator, any) error { return nil }

func (p *precedingPlugin) Start(*kernel.Kernel) error { return p.startError }

func (p *precedingPlugin) Stop(k *kernel.Kernel) error {
	if p.writingAtStop {
		k.Publish(writeEvent{})
	}
	return nil
}

func (*precedingPlugin) Destroy() error { return nil }
