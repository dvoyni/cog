//go:build amd64 || arm64

package host

import (
	"slices"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/host/internal/win32"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"golang.org/x/sys/windows"
)

// getCapture is GetCapture, which the tests read the window capturing the
// mouse with, and getCursorPosition and setWindowPosition GetCursorPos and
// SetWindowPos, which they move a window off the system's pointer with.
var (
	getCapture        = windows.NewLazySystemDLL("user32.dll").NewProc("GetCapture")
	getCursorPosition = windows.NewLazySystemDLL("user32.dll").NewProc("GetCursorPos")
	setWindowPosition = windows.NewLazySystemDLL("user32.dll").NewProc("SetWindowPos")
)

// moveOffThePointer moves handle's window to the right of and below the
// system's pointer, so that the pointer is not over it, keeping its size,
// order and activation.
func moveOffThePointer(handle win32.Window) {
	var pointer [2]int32
	_, _, _ = getCursorPosition.Call(uintptr(unsafe.Pointer(&pointer)))
	const noSize, noOrder, noActivate = 0x0001, 0x0004, 0x0010
	_, _, _ = setWindowPosition.Call(uintptr(handle), 0, uintptr(pointer[0]+100), uintptr(pointer[1]+100), 0, 0, noSize|noOrder|noActivate)
}

// capturing answers the window capturing the mouse, zero where none does.
func capturing() win32.Window {
	window, _, _ := getCapture.Call()
	return win32.Window(window)
}

// sendMouse sends handle the mouse's message at x and y, in pixels, through
// the window procedure, as Windows posts it, wParam's high word high.
func sendMouse(handle win32.Window, message uint32, high uintptr, x, y int32) {
	win32.SendMessage(handle, message, high<<16, win32.MakeMessagePoint(x, y))
}

// windowSpace answers x and y, in pixels of windows' window, in window space,
// at the scale it last reported.
func windowSpace(windows win32Windows, window platform.Window, x, y int32) platform.Point {
	opened := &windows.plugin.native.windows[windows.plugin.native.find(window)]
	return opened.windowPoint(x, y)
}

// TestAMoveIntoAnotherWindowLeavesTheOneBefore moves the pointer in a
// window, then in another, as Windows sends it, the first window's leave
// arriving late: the pointer enters the first where it moved, leaves it as
// it enters the second, and the late leave is no leave of the second.
func TestAMoveIntoAnotherWindowLeavesTheOneBefore(t *testing.T) {
	windows, opened := openTestWindows(t, 2)
	first, _ := WindowHandle(windows.plugin, opened[0])
	second, _ := WindowHandle(windows.plugin, opened[1])

	changes := pumpKeys(windows, func() {
		sendMouse(first, win32.MessageMouseMove, 0, 10, 20)
		sendMouse(first, win32.MessageMouseMove, 0, 12, 24)
		sendMouse(second, win32.MessageMouseMove, 0, 30, 40)
		win32.SendMessage(first, win32.MessageMouseLeave, 0, 0)
	})
	want := []input.Change{
		{Kind: input.ChangePointerEnter, Window: opened[0], Position: windowSpace(windows, opened[0], 10, 20)},
		{Kind: input.ChangePointerMove, Window: opened[0], Position: windowSpace(windows, opened[0], 12, 24)},
		{Kind: input.ChangePointerLeave, Window: opened[0]},
		{Kind: input.ChangePointerEnter, Window: opened[1], Position: windowSpace(windows, opened[1], 30, 40)},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("the moves across two windows reported %v, want %v", changes, want)
	}

	changes = pumpKeys(windows, func() { win32.SendMessage(second, win32.MessageMouseLeave, 0, 0) })
	if want := []input.Change{{Kind: input.ChangePointerLeave, Window: opened[1]}}; !slices.Equal(changes, want) {
		t.Errorf("the second window's leave reported %v, want %v", changes, want)
	}
}

// TestAPressCapturesTheMouseUntilTheLastReleaseWhichEndsTheLeaveHeldOff
// presses two buttons in a shown window the pointer entered and releases
// them, the system's pointer moved off it, as a drag out of the window: the
// mouse is captured to the window from the first press to the last
// release, the leave Windows tells meanwhile is held off, and the capture's
// end reports it.
func TestAPressCapturesTheMouseUntilTheLastReleaseWhichEndsTheLeaveHeldOff(t *testing.T) {
	windows, source, window, handle := cursorTestWindows(t, false)
	platformtest.RunOnMainThread(func() {
		moveOffThePointer(handle)
		windows.Pump(nil)
		source.AppendChanges(nil)
	})
	// Windows sends the window capturing the mouse a move of the system's
	// pointer as the capture changes, at a time of its own, which the plugin
	// reports as a drag outside the window; the test makes no move, so moves
	// are left out of what it compares.
	pump := func(make func()) (changes []input.Change, captured win32.Window) {
		platformtest.RunOnMainThread(func() {
			make()
			windows.Pump(nil)
			changes = slices.DeleteFunc(source.AppendChanges(nil), func(change input.Change) bool { return change.Kind == input.ChangePointerMove })
			captured = capturing()
		})
		return changes, captured
	}
	at := windowSpace(windows, window, 10, 20)

	changes, captured := pump(func() {
		sendMouse(handle, win32.MessageMouseMove, 0, 10, 20)
		sendMouse(handle, win32.MessageLeftButtonDown, 0, 10, 20)
		sendMouse(handle, win32.MessageRightButtonDown, 0, 10, 20)
	})
	want := []input.Change{
		{Kind: input.ChangePointerEnter, Window: window, Position: at},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: at},
		{Kind: input.ChangeKey, Window: window, Key: input.KeyMouseRight, Pressed: true, Position: at},
	}
	if !slices.Equal(changes, want) || captured != handle {
		t.Errorf("the enter and the presses reported %v, captured by %v, want %v, captured by %v", changes, captured, want, handle)
	}
	changes, captured = pump(func() { sendMouse(handle, win32.MessageLeftButtonUp, 0, 10, 20) })
	release := input.Change{Kind: input.ChangeKey, Window: window, Key: input.KeyMouseLeft, Position: at}
	if want := []input.Change{release}; !slices.Equal(changes, want) || captured != handle {
		t.Errorf("the first release, with the leave Windows told, reported %v, captured by %v, want %v, captured by %v", changes, captured, want, handle)
	}
	changes, captured = pump(func() { sendMouse(handle, win32.MessageRightButtonUp, 0, 10, 20) })
	release.Key = input.KeyMouseRight
	if want := []input.Change{release}; !slices.Equal(changes, want) || captured != 0 {
		t.Errorf("the last release reported %v, captured by %v, want %v, captured by none", changes, captured, want)
	}
	changes, _ = pump(func() {})
	if want := []input.Change{{Kind: input.ChangePointerLeave, Window: window}}; !slices.Equal(changes, want) {
		t.Errorf("the pump after the capture ended reported %v, want %v", changes, want)
	}
}

// TestBothWheelsTurningAreOneScrollInLinesWithTheModifiersInForce turns the
// wheel by a line toward the user and the horizontal wheel by two and a half
// to the right, as Windows sends a diagonal scroll, then the wheel alone
// twice, with Shift held: the two wheels at once are one scroll, in lines,
// where the pointer is on the screen in the window, carrying Shift, and the
// wheel turning after it, and again, are two scrolls more.
func TestBothWheelsTurningAreOneScrollInLinesWithTheModifiersInForce(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	shift := keyboardOf(win32.VirtualKeyShift, win32.VirtualKeyLeftShift)
	none := keyboardOf()
	var at platform.Point

	changes := pumpKeys(windows, func() {
		x, y := win32.ClientToScreen(handle, 10, 20)
		at = windowSpace(windows, opened[0], 10, 20)
		win32.SetKeyboard(&shift)
		sendMouse(handle, win32.MessageMouseWheel, uintptr(uint16(0x10000-win32.WheelDelta)), x, y)
		sendMouse(handle, win32.MessageMouseHorizontalWheel, 5*win32.WheelDelta/2, x, y)
		sendMouse(handle, win32.MessageMouseWheel, win32.WheelDelta, x, y)
		sendMouse(handle, win32.MessageMouseWheel, win32.WheelDelta, x, y)
		win32.SetKeyboard(&none)
	})
	want := []input.Change{
		{Kind: input.ChangeScroll, Window: opened[0], Position: at, ScrollDelta: platform.Point{X: 2.5, Y: 1}, ScrollLines: true, Modifiers: input.ModifierShift},
		{Kind: input.ChangeScroll, Window: opened[0], Position: at, ScrollDelta: platform.Point{Y: -1}, ScrollLines: true, Modifiers: input.ModifierShift},
		{Kind: input.ChangeScroll, Window: opened[0], Position: at, ScrollDelta: platform.Point{Y: -1}, ScrollLines: true, Modifiers: input.ModifierShift},
	}
	if !slices.Equal(changes, want) {
		t.Errorf("the wheels reported %v, want %v", changes, want)
	}
}

// TestASideButtonIsItsKeyAndAReleaseNotPressedHereIsReported presses and
// releases each side button, as Windows names them in wParam's high word,
// then releases the middle button, pressed in no window of the plugin's:
// each side button is its key, and the release is reported for input, which
// drops a release of a key not held, without capturing the mouse.
func TestASideButtonIsItsKeyAndAReleaseNotPressedHereIsReported(t *testing.T) {
	windows, opened := openTestWindows(t, 1)
	handle, _ := WindowHandle(windows.plugin, opened[0])
	var captured win32.Window

	changes := pumpKeys(windows, func() {
		sendMouse(handle, win32.MessageExtraButtonDown, win32.ExtraButton1, 0, 0)
		sendMouse(handle, win32.MessageExtraButtonUp, win32.ExtraButton1, 0, 0)
		sendMouse(handle, win32.MessageExtraButtonDown, win32.ExtraButton2, 0, 0)
		sendMouse(handle, win32.MessageExtraButtonUp, win32.ExtraButton2, 0, 0)
		sendMouse(handle, win32.MessageMiddleButtonUp, 0, 0, 0)
		captured = capturing()
	})
	var want []input.Change
	for _, key := range []input.Key{input.KeyMouse4, input.KeyMouse5} {
		want = append(want, input.Change{Kind: input.ChangeKey, Window: opened[0], Key: key, Pressed: true}, input.Change{Kind: input.ChangeKey, Window: opened[0], Key: key})
	}
	want = append(want, input.Change{Kind: input.ChangeKey, Window: opened[0], Key: input.KeyMouseMiddle})
	if !slices.Equal(changes, want) || captured != 0 {
		t.Errorf("the side buttons and a release alone reported %v, captured by %v, want %v, captured by none", changes, captured, want)
	}
}
