//go:build amd64 || arm64

package appkit

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/platform/platformtest"
)

// TestMain keeps the main thread, where AppKit is called.
func TestMain(m *testing.M) { platformtest.RunMain(m) }

// onMainThread loads the binding and starts the application, then runs run
// on the main thread, failing the test where the binding does not load.
func onMainThread(t *testing.T, run func()) {
	t.Helper()
	if err := Load(); err != nil {
		t.Fatal(err)
	}
	platformtest.RunOnMainThread(func() {
		StartApplication()
		run()
	})
}

// testSelector answers the selector named name, for what the tests ask of
// AppKit beside the binding.
func testSelector(name string) uintptr {
	startText()
	words[0] = cString(name)
	return call(selRegisterName, 1)
}

func TestAWindowsLayerIsAMetalLayerItsContentViewHostsAtItsBackingScale(t *testing.T) {
	var isMetalLayer, hosted bool
	var width, height, scale, contentsScale float64
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		isMetalLayer = boolResult(send1(window.Layer(), testSelector("isKindOfClass:"), classCAMetalLayer))
		hosted = send(send(window.window, selContentView), testSelector("layer")) == window.Layer()
		width, height = window.ContentSize()
		scale = window.BackingScaleFactor()
		contentsScale = newInvocation(classCAMetalLayer, testSelector("contentsScale")).floatOf(window.Layer())
	})

	if !isMetalLayer || !hosted {
		t.Errorf("the window's layer is a CAMetalLayer %v, hosted by its content view %v, want both", isMetalLayer, hosted)
	}
	if width != 160 || height != 120 {
		t.Errorf("the window's content is %vx%v, want 160x120", width, height)
	}
	if scale <= 0 || contentsScale != scale {
		t.Errorf("the layer's contentsScale is %v, want the window's backing scale, %v", contentsScale, scale)
	}
}

// TestTheUsersCloseIsANoticeOfTheWindowsTagAndKeepsItOpen reads the close
// notices alone, since others may come beside them: performClose: runs the
// run loop as it highlights the close button, which may deliver what AppKit
// tells of the window shown meanwhile, as GitHub's macOS runner tells two
// NoticeScreenChanged, the window landing on its screen.
func TestTheUsersCloseIsANoticeOfTheWindowsTagAndKeepsItOpen(t *testing.T) {
	var told []Notice
	var visible bool
	onMainThread(t, func() {
		window, err := OpenWindow(7, "appkit test", 160, 120, false)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		ClearNotices()

		window.PerformClose()

		told = slices.DeleteFunc(slices.Clone(Notices()), func(notice Notice) bool { return notice.Kind != NoticeCloseRequested })
		ClearNotices()
		visible = boolResult(send(window.window, testSelector("isVisible")))
	})

	if want := []Notice{{Kind: NoticeCloseRequested, Tag: 7}}; !slices.Equal(told, want) {
		t.Errorf("the user's close told %v, want %v", told, want)
	}
	if !visible {
		t.Error("the window closed at the user's close")
	}
}

// pumpUntil hands AppKit its events until done answers true, and answers
// false when that takes over 5s.
func pumpUntil(done func() bool) bool {
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); time.Sleep(time.Millisecond) {
		pool := PushPool()
		for event := NextEvent(); event != 0; event = NextEvent() {
			SendEvent(event)
		}
		PopPool(pool)
		if done() {
			return true
		}
	}
	return false
}

func TestAMinimizedWindowHiddenIsRestoredWithANoticeOfItsResize(t *testing.T) {
	var minimized, restored bool
	var told []Notice
	onMainThread(t, func() {
		window, err := OpenWindow(3, "appkit test", 160, 120, false)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		window.Minimize()
		if minimized = pumpUntil(window.Minimized); !minimized {
			return
		}
		ClearNotices()

		window.Hide()

		told = slices.Clone(Notices())
		ClearNotices()
		restored = !window.Minimized()
	})

	if !minimized {
		t.Fatal("the window was not minimized 5s after it was asked")
	}
	if want := []Notice{{Kind: NoticeResized, Tag: 3}}; !restored || !slices.Equal(told, want) {
		t.Errorf("hiding the minimized window left it minimized %v and told %v, want it restored and %v", !restored, told, want)
	}
}
