//go:build amd64 || arm64

package appkit

import (
	"errors"
	"testing"
	"time"

	"github.com/ebitengine/purego"
)

// unansweredKeys counts the keys going down that reached the end of a probed
// window's responder chain, where AppKit beeps for them.
var unansweredKeys int

// countUnanswered is the probes' keyDown:, counting the key that reached it.
func countUnanswered(_, _, _ uintptr) { unansweredKeys++ }

// probeClass is a subclass of NSResponder whose keyDown: counts, registered
// by probeResponderChain once per process.
var probeClass uintptr

// probeResponderChain puts a probe at the end of w's responder chain, after
// the window and the responders after it, whose keyDown: counts the keys
// that reach it where AppKit would beep, and answers the function taking it
// away again.
func probeResponderChain(t *testing.T, w Window) func() {
	t.Helper()
	if probeClass == 0 {
		startText()
		words[0], words[1], words[2] = classNSResponder, cString("CogPlatformNativeResponderProbe"), 0
		probeClass = call(allocateClassPair, 3)
		if probeClass == 0 || !addMethodTo(probeClass, delegateMethod{selKeyDown, purego.NewCallback(countUnanswered), "v@:@"}) {
			t.Fatal("making the responder probes' class")
		}
		words[0] = probeClass
		call(registerClassPair, 1)
	}
	last, nextResponder := w.window, testSelector("nextResponder")
	for next := send(last, nextResponder); next != 0; next = send(last, nextResponder) {
		last = next
	}
	probe := send(probeClass, selNew)
	send1(last, selSetNextResponder, probe)
	return func() {
		send1(last, selSetNextResponder, 0)
		Release(probe)
	}
}

// TestAnUnboundCommandChordReachesNoEndOfTheResponderChain posts ⌘S, which
// no menu item takes, to a window with no field edited and one with a field
// edited, and hands it to the window as the application hands its key
// window a key equivalent no menu took, since AppKit makes no window of a
// test key: the window delegate takes it, so it reaches no
// noResponderFor:, where AppKit beeps.
func TestAnUnboundCommandChordReachesNoEndOfTheResponderChain(t *testing.T) {
	const codeS = 0x01
	for _, edited := range []bool{false, true} {
		var unanswered int
		var errs []error
		onMainThread(t, func() {
			window, err := OpenWindow(1, "appkit test", 160, 120, true)
			if err != nil {
				t.Error(err)
				return
			}
			defer Release(window.Layer())
			defer window.Close()
			defer probeResponderChain(t, window)()
			window.SetEdited(edited)
			unansweredKeys = 0
			errs = append(errs,
				PostKey(window, EventKeyDown, codeS, FlagCommand, false, 's'),
				PostKey(window, EventKeyUp, codeS, FlagCommand, false, 's'))
			read := 0
			for deadline := time.Now().Add(5 * time.Second); read < 2 && time.Now().Before(deadline); time.Sleep(10 * time.Millisecond) {
				pool := PushPool()
				for event := NextEvent(); event != 0; event = NextEvent() {
					send1(window.window, selSendEvent, event)
					if TypeOf(event).IsKey() {
						read++
					}
				}
				PopPool(pool)
			}
			if read < 2 {
				errs = append(errs, errors.New("⌘S posted was not read within 5s"))
			}
			unanswered = unansweredKeys
		})
		for _, err := range errs {
			if err != nil {
				t.Fatal(err)
			}
		}
		if unanswered != 0 {
			t.Errorf("with a field edited %v, ⌘S, which no menu item takes, reached the end of the window's responder chain %d times, where AppKit beeps, want never", edited, unanswered)
		}
	}
}
