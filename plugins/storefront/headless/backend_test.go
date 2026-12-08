package headless_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/storefront"
)

// newBackend answers the backend the headless plugin hands Config.TakeBackend
// as the socket sees it, so the test fails to build if it stops being one.
func newBackend(t *testing.T) storefront.BackendSocket {
	t.Helper()
	_, _, backend := spawn(t, nil)
	return backend
}

func TestUnlockAchievementSucceeds(t *testing.T) {
	if err := newBackend(t).UnlockAchievement("ACH_WIN"); err != nil {
		t.Fatalf("UnlockAchievement answered %v, want nil", err)
	}
}

func TestSetStatSucceeds(t *testing.T) {
	if err := newBackend(t).SetStat("STAT_WINS", 3); err != nil {
		t.Fatalf("SetStat answered %v, want nil", err)
	}
}

func TestStoreSucceeds(t *testing.T) {
	if err := newBackend(t).Store(); err != nil {
		t.Fatalf("Store answered %v, want nil", err)
	}
}

func TestLanguageIsNone(t *testing.T) {
	if got := newBackend(t).Language(); got != "" {
		t.Fatalf("Language answered %q, want \"\"", got)
	}
}

func TestPlayerNameIsNone(t *testing.T) {
	if got := newBackend(t).PlayerName(); got != "" {
		t.Fatalf("PlayerName answered %q, want \"\"", got)
	}
}

func TestShowStorePageOpensNothing(t *testing.T) {
	if newBackend(t).ShowStorePage(480) {
		t.Fatal("ShowStorePage answered true, want false")
	}
}

func TestUpdateSucceeds(t *testing.T) {
	if err := newBackend(t).Update(); err != nil {
		t.Fatalf("Update answered %v, want nil", err)
	}
}

// Close is the last call, after which nothing else is called; it does
// nothing, so it is only seen not to panic.
func TestCloseDoesNothing(t *testing.T) {
	newBackend(t).Close()
}
