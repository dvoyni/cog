//go:build (amd64 || arm64) && !race

package appkit

import "testing"

// TestPostingAFocusChangeAllocatesNothing posts a window's focus changes,
// once warm: it allocates nothing, as a make of the driver's must. The race
// detector's runtime allocates on its own, so it does not run under it.
func TestPostingAFocusChangeAllocatesNothing(t *testing.T) {
	var allocations float64
	var err error
	onMainThread(t, func() {
		window, openErr := OpenWindow(1, "appkit test", 160, 120, true)
		if openErr != nil {
			err = openErr
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		if err = window.PostFocus(false); err != nil {
			return
		}
		focused := false
		allocations = testing.AllocsPerRun(100, func() {
			focused = !focused
			err = window.PostFocus(focused)
		})
		pool := PushPool()
		for event := NextEvent(); event != 0; event = NextEvent() {
			SendEvent(event)
		}
		PopPool(pool)
		ClearNotices()
	})
	if err != nil {
		t.Fatal(err)
	}

	if allocations != 0 {
		t.Errorf("a focus change posted made %v allocations, want none", allocations)
	}
}
