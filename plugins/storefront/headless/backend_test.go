package headless_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/storefront"
	"github.com/dvoyni/cog/plugins/storefront/headless"
)

// newBackend answers a headless backend as the socket sees it, so the test
// fails to build if it stops being one.
func newBackend() storefront.BackendSocket { return headless.NewBackend() }

func TestUnlockAchievementSucceeds(t *testing.T) {
	if err := newBackend().UnlockAchievement("ACH_WIN"); err != nil {
		t.Fatalf("UnlockAchievement answered %v, want nil", err)
	}
}

func TestSetStatSucceeds(t *testing.T) {
	if err := newBackend().SetStat("STAT_WINS", 3); err != nil {
		t.Fatalf("SetStat answered %v, want nil", err)
	}
}

func TestStoreSucceeds(t *testing.T) {
	if err := newBackend().Store(); err != nil {
		t.Fatalf("Store answered %v, want nil", err)
	}
}

func TestLanguageIsNone(t *testing.T) {
	if got := newBackend().Language(); got != "" {
		t.Fatalf("Language answered %q, want \"\"", got)
	}
}

func TestPlayerNameIsNone(t *testing.T) {
	if got := newBackend().PlayerName(); got != "" {
		t.Fatalf("PlayerName answered %q, want \"\"", got)
	}
}

func TestShowTextInputOpensNothing(t *testing.T) {
	if newBackend().ShowTextInput(storefront.TextFieldBounds{X: 10, Y: 20, Width: 300, Height: 40}) {
		t.Fatal("ShowTextInput answered true, want false")
	}
}

func TestShowStorePageOpensNothing(t *testing.T) {
	if newBackend().ShowStorePage(480) {
		t.Fatal("ShowStorePage answered true, want false")
	}
}

func TestHideTextInputDoesNothing(t *testing.T) {
	newBackend().HideTextInput()
}

func TestUpdateSucceeds(t *testing.T) {
	if err := newBackend().Update(); err != nil {
		t.Fatalf("Update answered %v, want nil", err)
	}
}

// Close is the last call, after which nothing else is called; it does
// nothing, so it is only seen not to panic.
func TestCloseDoesNothing(t *testing.T) {
	newBackend().Close()
}
