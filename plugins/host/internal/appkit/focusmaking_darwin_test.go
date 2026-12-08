//go:build amd64 || arm64

package appkit

import (
	"slices"
	"testing"
)

// TestAFocusChangePostedIsToldAfterTheEventsPostedBeforeIt posts a crossing,
// a key going down and the window's focus loss, then its gain, and reads
// them as the pump does, taking the notices after each read and after each
// event handed to the application: the delegate is told each change after
// the key, though the crossing pending ahead of the key has
// nextEventMatchingMask: run the run loop before it answers the key.
func TestAFocusChangePostedIsToldAfterTheEventsPostedBeforeIt(t *testing.T) {
	const codeW = 0x0D
	var read []string
	var errs []error
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		takeNotices := func() {
			for _, notice := range Notices() {
				switch notice.Kind {
				case NoticeFocused:
					read = append(read, "focused")
				case NoticeUnfocused:
					read = append(read, "unfocused")
				}
			}
			ClearNotices()
		}
		pool := PushPool()
		for NextEvent() != 0 {
		}
		PopPool(pool)
		ClearNotices()
		for _, focused := range []bool{false, true} {
			window.PostCrossing(true)
			errs = append(errs, PostKey(window, EventKeyDown, codeW, 0, false, 0), window.PostFocus(focused))
			pool := PushPool()
			for {
				event := NextEvent()
				takeNotices()
				if event == 0 {
					break
				}
				if TypeOf(event) == EventKeyDown {
					read = append(read, "key")
				} else {
					SendEvent(event)
				}
				takeNotices()
			}
			PopPool(pool)
		}
	})
	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}

	if want := []string{"key", "unfocused", "key", "focused"}; !slices.Equal(read, want) {
		t.Errorf("a key and a focus change posted after it were read as %v, want %v", read, want)
	}
}
