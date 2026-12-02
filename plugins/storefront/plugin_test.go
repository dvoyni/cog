package storefront_test

import (
	"fmt"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/storefront"
)

func TestTheReadsAreTheBackends(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{language: "pt-BR", playerName: "Ada"}
	spawn(t, h, backend, nil)
	var language, playerName string
	h.runRead(func(resource storefront.Storefront) {
		language = resource.Language()
		playerName = resource.PlayerName()
	})
	if language != "pt-BR" || playerName != "Ada" {
		t.Fatalf("the reads answered %q and %q, want \"pt-BR\" and \"Ada\"", language, playerName)
	}
	wantCalls(t, backend, "Language", "PlayerName")
}

func TestAReadHandleCannotBeAssertedIntoWriting(t *testing.T) {
	h := &harness{}
	spawn(t, h, &fakeBackend{}, nil)
	var writable bool
	h.runRead(func(resource storefront.Storefront) {
		_, writable = resource.(storefront.WriteStorefront)
	})
	if writable {
		t.Fatal("the Storefront under the read lock asserts into a WriteStorefront")
	}
}

func TestTheResourceAnswersFromAJobScheduledInStart(t *testing.T) {
	h := &harness{readingAtStart: true}
	var language string
	h.read = func(resource storefront.Storefront) { language = resource.Language() }
	spawn(t, h, &fakeBackend{language: "en"}, nil)
	h.wait(h.startRead)
	if language != "en" {
		t.Fatalf("a read scheduled in Start answered %q, want \"en\"", language)
	}
}

func TestUnlocksAndStatsReachTheBackendInOrder(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_WINS", 3)
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_WINS", 4)
	})
	wantCalls(t, backend, "UnlockAchievement ACH_WIN", "SetStat STAT_WINS 3", "UnlockAchievement ACH_WIN", "SetStat STAT_WINS 4")
	if logged := h.loggedErrors(); len(logged) != 0 {
		t.Fatalf("accepted calls logged %q, want nothing", logged)
	}
}

func TestARefusedNameIsAnErrorOnceAndTheCallsAfterItGoOn(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{refusedNames: []string{"ACH_TYPO", "STAT_TYPO"}}
	spawn(t, h, backend, nil)
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("ACH_TYPO")
		writable.UnlockAchievement("ACH_WIN")
		writable.SetStat("STAT_TYPO", 1)
		writable.SetStat("STAT_WINS", 2)
	})
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("ACH_TYPO")
		writable.SetStat("STAT_TYPO", 3)
	})
	wantCalls(t, backend,
		"UnlockAchievement ACH_TYPO", "UnlockAchievement ACH_WIN", "SetStat STAT_TYPO 1", "SetStat STAT_WINS 2",
		"UnlockAchievement ACH_TYPO", "SetStat STAT_TYPO 3")
	want := []string{`fake: "ACH_TYPO" is refused`, `fake: "STAT_TYPO" is refused`}
	if got := h.loggedErrors(); !slices.Equal(got, want) {
		t.Fatalf("the refusals logged %q, want %q, each once", got, want)
	}
}

// An achievement and a stat refused under the same name are two refusals,
// each under its own key.
func TestARefusedAchievementAndStatOfOneNameAreEachAnError(t *testing.T) {
	h := &harness{}
	spawn(t, h, &fakeBackend{refusedNames: []string{"WINS"}}, nil)
	h.runWrite(func(writable storefront.WriteStorefront) {
		writable.UnlockAchievement("WINS")
		writable.SetStat("WINS", 1)
	})
	if logged := h.loggedErrors(); len(logged) != 2 {
		t.Fatalf("an achievement and a stat refused under one name logged %q, want two errors", logged)
	}
}

func TestTheKeyboardReachesTheBackend(t *testing.T) {
	h := &harness{}
	backend := &fakeBackend{opensTextInput: true}
	spawn(t, h, backend, nil)
	field := storefront.TextFieldBounds{X: 10, Y: 20, Width: 300, Height: 40}
	var opened bool
	h.runWrite(func(writable storefront.WriteStorefront) {
		opened = writable.ShowTextInput(field)
		writable.HideTextInput()
	})
	if !opened {
		t.Fatal("ShowTextInput answered false where the backend opened its keyboard")
	}
	wantCalls(t, backend, fmt.Sprintf("ShowTextInput %v", field), "HideTextInput")
}

func TestShowTextInputAnswersFalseWhenNoKeyboardOpens(t *testing.T) {
	h := &harness{}
	spawn(t, h, &fakeBackend{}, nil)
	opened := true
	h.runWrite(func(writable storefront.WriteStorefront) {
		opened = writable.ShowTextInput(storefront.TextFieldBounds{})
	})
	if opened {
		t.Fatal("ShowTextInput answered true where the backend opened no keyboard")
	}
}

func TestTheStorePageReachesTheBackend(t *testing.T) {
	for _, opens := range []bool{true, false} {
		h := &harness{}
		backend := &fakeBackend{opensStorePage: opens}
		spawn(t, h, backend, nil)
		opened := !opens
		h.runWrite(func(writable storefront.WriteStorefront) {
			opened = writable.ShowStorePage(480)
		})
		if opened != opens {
			t.Errorf("ShowStorePage answered %t where the backend answered %t", opened, opens)
		}
		wantCalls(t, backend, "ShowStorePage 480")
	}
}

// A composition with no backend is a composition error: storefront's socket
// is required.
func TestASpawnWithNoBackendPanics(t *testing.T) {
	defer func() {
		if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), "BackendSocket") {
			t.Fatalf("a spawn with no backend panicked with %v, want a panic naming the BackendSocket", recovered)
		}
	}()
	spawn(t, &harness{}, nil, nil)
}

func TestANegativeStoreIntervalPanics(t *testing.T) {
	defer func() {
		if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), "StoreInterval") {
			t.Fatalf("a negative StoreInterval panicked with %v, want a panic naming it", recovered)
		}
	}()
	spawn(t, &harness{}, &fakeBackend{}, &storefront.Config{StoreInterval: -time.Second})
}
