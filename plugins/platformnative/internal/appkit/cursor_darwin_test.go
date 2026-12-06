//go:build amd64 || arm64

package appkit

import (
	"math"
	"os"
	"testing"
	"unsafe"
)

func TestEveryShapeHasACursorOfItsOwnAndAnInvisibleOneThatShowAsAsked(t *testing.T) {
	var made map[Cursor]bool
	var unshown []CursorShape
	onMainThread(t, func() {
		made = map[Cursor]bool{}
		for shape := range cursorShapes {
			for _, invisible := range []bool{false, true} {
				cursor := ShapeCursor(shape, invisible)
				made[cursor] = true
				cursor.Show()
				if CurrentCursor() != cursor {
					unshown = append(unshown, shape)
				}
			}
		}
	})

	if len(made) != 2*int(cursorShapes) || made[0] {
		t.Errorf("the %d shapes made %d cursors of their own, want one and an invisible one each", cursorShapes, len(made))
	}
	if len(unshown) > 0 {
		t.Errorf("the shapes %v did not show as their cursors", unshown)
	}
}

func TestTheMoveAndWaitCursorsAreHIServicesOwnWithTheWaitsFirstFrame(t *testing.T) {
	for _, file := range []string{"move", "busybutclickable"} {
		if _, err := os.Stat(hiServicesCursors + file + "/cursor.pdf"); err != nil {
			t.Skipf("this macOS has no HIServices cursor %s: %v", file, err)
		}
	}
	var move, closedHand, wait, arrow Cursor
	var waitSize cgSize
	onMainThread(t, func() {
		move, wait = ShapeCursor(CursorMove, false), ShapeCursor(CursorWait, false)
		closedHand, arrow = Cursor(send(classNSCursor, selClosedHandCursor)), Cursor(send(classNSCursor, selArrowCursor))
		waitSize = invokeSize.sizeOf(send(uintptr(wait), testSelector("image")))
	})

	if move == closedHand || wait == arrow {
		t.Errorf("the move cursor is the closed hand %v, the wait cursor the arrow %v, want HIServices' files", move == closedHand, wait == arrow)
	}
	if waitSize.height <= 0 || waitSize.height > 2*waitSize.width {
		t.Errorf("the wait cursor is %vx%v, want one frame of HIServices' strip", waitSize.width, waitSize.height)
	}
}

func TestAWindowsContentViewKeepsTheCursorItsCursorRectShows(t *testing.T) {
	var ours bool
	var kept Cursor
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		view := send(window.window, selContentView)
		ours = boolResult(send1(view, testSelector("isMemberOfClass:"), contentViewClass))

		window.SetCursor(ShapeCursor(CursorCrosshair, false))
		send(view, selResetCursorRects)

		words[0], words[1] = view, contentViewCursor
		kept = Cursor(call(objectGetIvar, 2))
	})

	if !ours {
		t.Error("the window's content view is not of the binding's class")
	}
	if want := ShapeCursor(CursorCrosshair, false); kept != want {
		t.Errorf("the content view keeps the cursor %#x, want the crosshair, %#x", kept, want)
	}
}

func TestConfiningSetsTheContentsRectAndUnconfiningClearsIt(t *testing.T) {
	var canConfine bool
	var confined, unconfined, wantConfined cgRect
	var width, height float64
	onMainThread(t, func() {
		if canConfine = CanConfine(); !canConfine {
			return
		}
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		confinement := newInvocation(classNSWindow, testSelector("mouseConfinementRect"))
		wantConfined = invokeFrame.rectOf(send(window.window, selContentView))

		width, height = window.Confine()
		confined = confinement.rectOf(window.window)
		window.Unconfine()
		unconfined = confinement.rectOf(window.window)
	})

	if !canConfine {
		t.Skip("this macOS's NSWindow has no mouseConfinementRect")
	}
	if confined != wantConfined || width != 160 || height != 120 {
		t.Errorf("confining set %v, answering %vx%v, want the content's frame, %v", confined, width, height, wantConfined)
	}
	if unconfined != (cgRect{}) {
		t.Errorf("unconfining left %v, want the zero rect", unconfined)
	}
}

func TestAPostedCrossingIsReadAsTheWindowsCrossing(t *testing.T) {
	type crossing struct {
		ours, entered, isCrossing bool
	}
	var read []crossing
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		for _, entered := range []bool{true, false} {
			window.PostCrossing(entered)
			pool := PushPool()
			for event := NextEvent(); event != 0; event = NextEvent() {
				if crossed, entered, isCrossing := EventCrossing(event); isCrossing {
					read = append(read, crossing{ours: window.Is(crossed), entered: entered, isCrossing: isCrossing})
				}
				SendEvent(event)
			}
			PopPool(pool)
		}
	})

	want := []crossing{{ours: true, entered: true, isCrossing: true}, {ours: true, entered: false, isCrossing: true}}
	if len(read) != len(want) || read[0] != want[0] || read[1] != want[1] {
		t.Errorf("the posted crossings were read as %+v, want %+v", read, want)
	}
}

func TestPostingAndFollowingACrossingAndShowingACursorAllocateNothing(t *testing.T) {
	var allocations float64
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, true)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		entered := false
		allocations = testing.AllocsPerRun(100, func() {
			entered = !entered
			window.PostCrossing(entered)
			pool := PushPool()
			for event := NextEvent(); event != 0; event = NextEvent() {
				if _, _, isCrossing := EventCrossing(event); isCrossing {
					window.SetCursor(ShapeCursor(CursorIBeam, entered))
					ShapeCursor(CursorIBeam, entered).Show()
				}
				SendEvent(event)
			}
			window.IsKey()
			PopPool(pool)
		})
	})

	if allocations != 0 {
		t.Errorf("a crossing posted and followed, and a cursor set and shown, made %v allocations, want none", allocations)
	}
}

// mouseLocation answers where the system has the pointer, in AppKit's
// screen coordinates, from the bottom left corner of the main screen.
func mouseLocation() cgPoint {
	invocation := newClassInvocation(classNSEvent, testSelector("mouseLocation"))
	invocation.invoke(classNSEvent)
	var location cgPoint
	invocation.result(unsafe.Pointer(&location))
	return location
}

// near answers whether a and b are within half a point of each other.
func near(a, b cgPoint) bool {
	return math.Abs(a.x-b.x) <= 0.5 && math.Abs(a.y-b.y) <= 0.5
}

func TestAWarpMovesThePointerToThePointInTheContentFromItsTopLeftCorner(t *testing.T) {
	var warped, want cgPoint
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, false)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		content := window.contentOnScreen()
		want = cgPoint{x: content.origin.x + 10, y: content.origin.y + content.size.height - 20}

		if err := window.Warp(10, 20); err != nil {
			t.Error(err)
			return
		}
		warped = mouseLocation()
	})

	if !near(warped, want) {
		t.Errorf("the warp left the pointer at %v, want %v", warped, want)
	}
}

func TestALockHoldsThePointerInTheMiddleOfTheContentUntilUnlocked(t *testing.T) {
	var held, want cgPoint
	var lockedThen, lockedAfter bool
	onMainThread(t, func() {
		window, err := OpenWindow(1, "appkit test", 160, 120, false)
		if err != nil {
			t.Error(err)
			return
		}
		defer Release(window.Layer())
		defer window.Close()
		content := window.contentOnScreen()
		want = cgPoint{x: content.origin.x + 80, y: content.origin.y + 60}

		window.Lock()
		held, lockedThen = mouseLocation(), locked
		Unlock()
		lockedAfter = locked
	})

	if !lockedThen || lockedAfter {
		t.Errorf("the lock was held %v, and after the unlock %v, want held until unlocked", lockedThen, lockedAfter)
	}
	if !near(held, want) {
		t.Errorf("the lock held the pointer at %v, want the content's middle, %v", held, want)
	}
}
