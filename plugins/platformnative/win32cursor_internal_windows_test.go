//go:build amd64 || arm64

package platformnative

import (
	"slices"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// cursorTestWindows answers a plugin's window system and input source on
// Windows, and a window it has open at 320x240, shown unless hidden, stopping
// the system as the test ends.
func cursorTestWindows(t *testing.T, hidden bool) (win32Windows, win32Input, platform.Window, win32.Window) {
	t.Helper()
	p := NewPlugin()
	windows := win32Windows{unbuiltWindows: newUnbuiltWindows("Windows"), plugin: p}
	var window platform.Window
	var openErr error
	platformtest.RunOnMainThread(func() {
		openErr = windows.Open(window, platform.WindowEntry{Title: t.Name(), Size: platform.Size{Width: 320, Height: 240}, Hidden: hidden})
	})
	t.Cleanup(func() { platformtest.RunOnMainThread(func() { stopSystem(p) }) })
	if openErr != nil {
		t.Fatal(openErr)
	}
	handle, _ := WindowHandle(p, window)
	return windows, win32Input{plugin: p}, window, handle
}

// holdCursor asks mode of window's cursor through windows, and pumps until it
// is in force, skipping where Windows gives the window no focus within 5 s.
func holdCursor(t *testing.T, windows win32Windows, window platform.Window, mode platform.CursorMode) {
	t.Helper()
	var setErr error
	inForce := false
	platformtest.RunOnMainThread(func() { setErr = windows.SetCursor(window, platform.CursorRequest{Mode: mode}) })
	if setErr != nil {
		t.Fatal(setErr)
	}
	for deadline := time.Now().Add(5 * time.Second); !inForce && time.Now().Before(deadline); {
		platformtest.RunOnMainThread(func() {
			windows.Pump(nil)
			inForce = windows.EffectiveCursorMode(window) == mode
		})
	}
	if !inForce {
		t.Skip("the shown window never took the focus")
	}
}

// TestALockedCursorsRawMotionIsReportedAllocatingNothing locks the cursor to
// a window with the focus: the cursor is held at the window's centre, the
// mouse's raw motion is reported as a pointer move by it in window space,
// with no allocation once the changes appended to have room, and the hold
// goes once the lock is asked off.
func TestALockedCursorsRawMotionIsReportedAllocatingNothing(t *testing.T) {
	windows, source, window, handle := cursorTestWindows(t, false)
	holdCursor(t, windows, window, platform.CursorModeLocked)
	var clip, client win32.Rectangle
	var scale float32
	platformtest.RunOnMainThread(func() {
		clip, client = win32.CursorClip(), win32.ClientRectangle(handle)
		scale = float32(win32.DPI(handle)) / win32.DefaultDPI
	})
	centreX, centreY := (client.Left+client.Right)/2, (client.Top+client.Bottom)/2
	if want := (win32.Rectangle{Left: centreX, Top: centreY, Right: centreX + 1, Bottom: centreY + 1}); clip != want {
		t.Errorf("the locked cursor is held to %v, want the window's centre, %v", clip, want)
	}

	var raw win32.RawMouse
	raw.SetMotion(6, -8)
	changes := make([]input.Change, 0, 8)
	var allocations float64
	platformtest.RunOnMainThread(func() {
		move := func() {
			windows.plugin.native.receiveRawMouse(handle, &raw)
			windows.Pump(nil)
			changes = source.AppendChanges(changes[:0])
		}
		move()
		allocations = testing.AllocsPerRun(100, move)
	})

	if allocations != 0 {
		t.Errorf("a locked move allocated %v times, want 0", allocations)
	}
	want := []input.Change{{Kind: input.ChangePointerMove, Window: window, PointerDelta: platform.Point{X: 6 / scale, Y: -8 / scale}}}
	if !slices.Equal(changes, want) {
		t.Errorf("a locked raw move of 6, -8 at scale %v reported %v, want %v", scale, changes, want)
	}

	platformtest.RunOnMainThread(func() {
		_ = windows.SetCursor(window, platform.CursorRequest{})
		clip = win32.CursorClip()
	})
	if clip.Right-clip.Left <= 1 {
		t.Errorf("the cursor is still held to %v after the lock was asked off", clip)
	}
}

// TestAConfinedCursorIsHeldToTheClientAreaAgainAfterAResize confines the
// cursor to a window with the focus, then resizes the window: the cursor is
// held to its client area on the screen before and after.
func TestAConfinedCursorIsHeldToTheClientAreaAgainAfterAResize(t *testing.T) {
	windows, _, window, handle := cursorTestWindows(t, false)
	holdCursor(t, windows, window, platform.CursorModeConfined)
	var clip, client win32.Rectangle
	platformtest.RunOnMainThread(func() { clip, client = win32.CursorClip(), win32.ClientRectangle(handle) })
	if clip != client {
		t.Errorf("the confined cursor is held to %v, want the client area, %v", clip, client)
	}

	var resizeErr error
	platformtest.RunOnMainThread(func() {
		resizeErr = win32.SetClientSize(handle, 400, 300)
		windows.Pump(nil)
		clip, client = win32.CursorClip(), win32.ClientRectangle(handle)
	})
	if resizeErr != nil {
		t.Fatal(resizeErr)
	}
	if clip != client || client.Right-client.Left != 400 {
		t.Errorf("after the resize to 400x300 the cursor is held to %v, want the client area, %v", clip, client)
	}
}

// TestTheMotionQueuedBeforeAWarpIsDropped moves the cursor into a window with
// a pointer move of the window's queued before it: that move is dropped as
// the window receives it, and a move queued later is kept.
func TestTheMotionQueuedBeforeAWarpIsDropped(t *testing.T) {
	windows, _, window, handle := cursorTestWindows(t, true)
	moves := func() int {
		return len(slices.DeleteFunc(slices.Clone(windows.plugin.native.received), func(received receivedMessage) bool {
			return received.message != win32.MessageMouseMove
		}))
	}
	var errs [3]error
	var queuedBefore, queuedAfter int
	platformtest.RunOnMainThread(func() {
		errs[0] = win32.PostMessage(handle, win32.MessageMouseMove, 0, 0)
		errs[1] = windows.SetCursorPosition(window, platform.Point{X: 10, Y: 20})
		win32.DispatchMessages()
		queuedBefore = moves()
	})
	time.Sleep(50 * time.Millisecond)
	platformtest.RunOnMainThread(func() {
		errs[2] = win32.PostMessage(handle, win32.MessageMouseMove, 0, 0)
		win32.DispatchMessages()
		queuedAfter = moves()
	})

	for _, err := range errs {
		if err != nil {
			t.Fatal(err)
		}
	}
	if queuedBefore != 0 || queuedAfter != 1 {
		t.Errorf("%d moves queued before the warp and %d after it were received, want none and 1", queuedBefore, queuedAfter)
	}
}
