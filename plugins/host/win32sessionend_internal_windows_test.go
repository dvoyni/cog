//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/host/internal/win32"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// sendSessionEnd sends WM_QUERYENDSESSION of a logout to each of handles, as
// Windows asks each top-level window in turn, and answers the answers.
func sendSessionEnd(handles ...win32.Window) []uintptr {
	answers := make([]uintptr, 0, len(handles))
	for _, handle := range handles {
		answers = append(answers, win32.SendMessage(handle, win32.MessageQueryEndSession, 0, win32.EndSessionLogoff))
	}
	return answers
}

// collectCloseRequests pumps windows once and answers the close requests it
// reported.
func collectCloseRequests(windows win32Windows) []platform.WindowChange {
	var requested []platform.WindowChange
	for _, change := range windows.Pump(nil) {
		if change.Kind == platform.WindowChangeCloseRequested {
			requested = append(requested, change)
		}
	}
	return requested
}

// TestASessionEndIsHeldUntilEveryWindowCloses opens two windows and sends
// each WM_QUERYENDSESSION, as Windows does at a logout: each is answered
// FALSE, holding the session, both carry a block reason, and the pump
// reports one forced close request of each window. Closing the first leaves the
// second holding the session; once both are closed the session end is let
// go, so the next one, to the first window opened again, is held anew, its
// close request reported again.
func TestASessionEndIsHeldUntilEveryWindowCloses(t *testing.T) {
	windows, opened := openTestWindows(t, 2)
	windows.plugin.native.sessionEnd.timeout = 10 * time.Second
	first, _ := WindowHandle(windows.plugin, opened[0])
	second, _ := WindowHandle(windows.plugin, opened[1])
	var answers, laterAnswers []uintptr
	var blocked, secondBlockedAlone bool
	var requested, laterRequested []platform.WindowChange
	var errs []error

	platformtest.RunOnMainThread(func() {
		answers = sendSessionEnd(first, second)
		blocked = win32.SessionEndBlocked(first) && win32.SessionEndBlocked(second)
		requested = collectCloseRequests(windows)
		// Windows asking again while the session end is held reports nothing more.
		answers = append(answers, sendSessionEnd(first)...)
		requested = append(requested, collectCloseRequests(windows)...)
		errs = append(errs, windows.Close(opened[0]))
		windows.Pump(nil)
		secondBlockedAlone = win32.SessionEndBlocked(second)
		errs = append(errs, windows.Close(opened[1]))
		windows.Pump(nil)

		errs = append(errs, windows.Open(opened[0], platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}))
		windows.Pump(nil)
		reopened, _ := WindowHandle(windows.plugin, opened[0])
		laterAnswers = sendSessionEnd(reopened)
		laterRequested = collectCloseRequests(windows)
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	if !slices.Equal(answers, []uintptr{0, 0, 0}) {
		t.Errorf("WM_QUERYENDSESSION was answered %v, want FALSE each time, holding the session", answers)
	}
	if !blocked {
		t.Error("a window open carries no block reason after WM_QUERYENDSESSION, want both to")
	}
	want := []platform.WindowChange{
		{Kind: platform.WindowChangeCloseRequested, Window: opened[0], Forced: true},
		{Kind: platform.WindowChangeCloseRequested, Window: opened[1], Forced: true},
	}
	if !slices.Equal(requested, want) {
		t.Errorf("a session end reported %v, want one forced close request of each window open, %v", requested, want)
	}
	if !secondBlockedAlone {
		t.Error("the second window carries no block reason once the first closed, want it holding the session until it closes")
	}
	if !slices.Equal(laterAnswers, []uintptr{0}) {
		t.Errorf("the later WM_QUERYENDSESSION was answered %v, want FALSE", laterAnswers)
	}
	if !slices.Equal(laterRequested, want[:1]) {
		t.Errorf("the session end after every window closed reported %v, want %v, the first one let go", laterRequested, want[:1])
	}
}

// TestASessionEndIsLetGoOnceItsTimeoutPasses sends WM_QUERYENDSESSION to a
// game that ignores the close requests: the block reasons stay until
// SessionEndTimeout passes, and then the pump destroys them, the windows
// still open, and a later WM_QUERYENDSESSION is held anew.
func TestASessionEndIsLetGoOnceItsTimeoutPasses(t *testing.T) {
	const timeout = 300 * time.Millisecond
	windows, opened := openTestWindows(t, 2)
	windows.plugin.native.sessionEnd.timeout = timeout
	first, _ := WindowHandle(windows.plugin, opened[0])
	second, _ := WindowHandle(windows.plugin, opened[1])
	var requested []platform.WindowChange
	var blockedBefore, blockedAfter bool
	var held time.Duration

	platformtest.RunOnMainThread(func() {
		sendSessionEnd(first)
		sent := time.Now()
		requested = collectCloseRequests(windows)
		for time.Since(sent) < timeout/2 {
			windows.Pump(nil)
		}
		blockedBefore = win32.SessionEndBlocked(first) && win32.SessionEndBlocked(second)
		for deadline := sent.Add(5 * time.Second); time.Now().Before(deadline); time.Sleep(time.Millisecond) {
			windows.Pump(nil)
			if !win32.SessionEndBlocked(first) && !win32.SessionEndBlocked(second) {
				held = time.Since(sent)
				break
			}
		}
		blockedAfter = win32.SessionEndBlocked(first) || win32.SessionEndBlocked(second)
		sendSessionEnd(second)
		requested = append(requested, collectCloseRequests(windows)...)
	})

	if !blockedBefore {
		t.Error("a window carries no block reason before the timeout, want both to")
	}
	if blockedAfter {
		t.Error("a window still carries a block reason 5s after the session end, want them destroyed once the timeout passed")
	}
	if held < timeout {
		t.Errorf("the block reasons were destroyed after %v, want them held for the timeout, %v", held, timeout)
	}
	want := []platform.WindowChange{
		{Kind: platform.WindowChangeCloseRequested, Window: opened[0], Forced: true},
		{Kind: platform.WindowChangeCloseRequested, Window: opened[1], Forced: true},
		{Kind: platform.WindowChangeCloseRequested, Window: opened[0], Forced: true},
		{Kind: platform.WindowChangeCloseRequested, Window: opened[1], Forced: true},
	}
	if !slices.Equal(requested, want) {
		t.Errorf("two session ends, the first let go by its timeout, reported %v, want a forced close request of each window for each, %v", requested, want)
	}
}

// TestThePumpAllocatesNothingThroughASessionEnd gates the window procedure
// and Pump at zero allocations through a session end held and let go, its
// timeout passing at the next tick of the clock, once the changes they
// append to have room.
func TestThePumpAllocatesNothingThroughASessionEnd(t *testing.T) {
	windows, opened := openTestWindows(t, 2)
	windows.plugin.native.sessionEnd.timeout = time.Nanosecond
	first, _ := WindowHandle(windows.plugin, opened[0])
	changes := make([]platform.WindowChange, 0, 8)
	held := make([]platform.WindowChange, 0, 8)
	var allocations float64
	var answer uintptr

	platformtest.RunOnMainThread(func() {
		allocations = testing.AllocsPerRun(20, func() {
			answer = win32.SendMessage(first, win32.MessageQueryEndSession, 0, win32.EndSessionLogoff)
			changes = windows.Pump(changes[:0])
			for win32.SessionEndBlocked(first) {
				held = windows.Pump(held[:0])
			}
		})
	})

	if allocations != 0 {
		t.Errorf("a session end allocated %v times, want 0", allocations)
	}
	if answer != 0 {
		t.Errorf("WM_QUERYENDSESSION was answered %v, want FALSE", answer)
	}
	if len(changes) != len(opened) {
		t.Errorf("the last session end's pump appended %v, want a close request of each window", changes)
	}
}
