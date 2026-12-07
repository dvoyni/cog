//go:build amd64 || arm64

package platformnative_test

import (
	"math"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// What the driver answers for a point or a motion Windows, in whole pixels
// and counts, cannot carry at the window's scale, and for lines its wheels,
// in 120ths of a line, cannot.
var (
	errFractionalPoint  = platformtest.Unsupported("Windows places the pointer on whole pixels, which the point asked is not at the window's scale")
	errFractionalMotion = platformtest.Unsupported("the mouse's raw motion is in whole pixels, which the motion asked is not at the window's scale")
	errFractionalLines  = platformtest.Unsupported("Windows turns its wheels in 120ths of a line, which the lines asked are not")
)

// wholeTolerance is how far from a whole number a float32 asked may be to
// count as one.
const wholeTolerance = 1e-4

// Cross sends window what Windows sends as the pointer enters it, the
// WM_SETCURSOR of its client area and the WM_MOUSEMOVE where the system's
// pointer is, or what it posts as the pointer leaves a window tracking it,
// WM_MOUSELEAVE, through the window procedure at once.
func (d *driver) Cross(window platform.Window, entered bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if !entered {
		win32.SendMessage(handle, win32.MessageMouseLeave, 0, 0)
		return nil
	}
	win32.SendMessage(handle, win32.MessageSetCursor, uintptr(handle), win32.HitClient|win32.MessageMouseMove<<16)
	win32.SendMessage(handle, win32.MessageMouseMove, 0, win32.MakeMessagePoint(win32.CursorPosition(handle)))
	return nil
}

// rawMotion is the mouse's raw input Motion makes, kept here so that making
// it allocates nothing.
var rawMotion win32.RawMouse

// Motion makes the mouse's raw input moving by delta, which Windows sends as
// WM_INPUT to a window the cursor is locked to, handed where the window
// procedure hands what it reads of one, then sends window the WM_MOUSEMOVE to
// position through the window procedure at once, both in pixels at window's
// scale.
func (d *driver) Motion(window platform.Window, position, delta platform.Point) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	dx, dy, whole := pixels(handle, delta)
	if !whole {
		return errFractionalMotion
	}
	x, y, whole := pixels(handle, position)
	if !whole {
		return errFractionalPoint
	}
	rawMotion.SetMotion(dx, dy)
	platformnative.ReceiveRawMouse(d.plugin, handle, &rawMotion)
	win32.SendMessage(handle, win32.MessageMouseMove, 0, win32.MakeMessagePoint(x, y))
	return nil
}

// buttonMessages are the messages of each of the mouse's buttons going down,
// from KeyMouseLeft's, and the high word of the wParam of a side button's;
// a button's going up is the message after.
var buttonMessages = [...]struct {
	down       uint32
	sideButton uintptr
}{
	{win32.MessageLeftButtonDown, 0},
	{win32.MessageRightButtonDown, 0},
	{win32.MessageMiddleButtonDown, 0},
	{win32.MessageExtraButtonDown, win32.ExtraButton1},
	{win32.MessageExtraButtonDown, win32.ExtraButton2},
}

// Button sends window the message of button going down at position, or up,
// in pixels at window's scale, through the window procedure at once, as
// Windows posts it to the window under the pointer.
func (d *driver) Button(window platform.Window, button input.Key, pressed bool, position platform.Point) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	x, y, whole := pixels(handle, position)
	if !whole {
		return errFractionalPoint
	}
	made := buttonMessages[button-input.KeyMouseLeft]
	message := made.down
	if !pressed {
		message++
	}
	win32.SendMessage(handle, message, made.sideButton<<16, win32.MakeMessagePoint(x, y))
	return nil
}

// Wheel sends window WM_MOUSEWHEEL turning by lines' Y, away from the user
// as Windows counts it, then WM_MOUSEHWHEEL by its X, each where it turns,
// with the pointer at position, in pixels at window's scale on the screen,
// through the window procedure at once.
func (d *driver) Wheel(window platform.Window, lines, position platform.Point) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	x, y, whole := pixels(handle, position)
	if !whole {
		return errFractionalPoint
	}
	turnX, wholeX := wholeNumber(float64(lines.X) * win32.WheelDelta)
	turnY, wholeY := wholeNumber(-float64(lines.Y) * win32.WheelDelta)
	if !wholeX || !wholeY {
		return errFractionalLines
	}
	at := win32.MakeMessagePoint(win32.ClientToScreen(handle, x, y))
	if turnY != 0 || turnX == 0 {
		win32.SendMessage(handle, win32.MessageMouseWheel, uintptr(uint16(int16(turnY)))<<16, at)
	}
	if turnX != 0 {
		win32.SendMessage(handle, win32.MessageMouseHorizontalWheel, uintptr(uint16(int16(turnX)))<<16, at)
	}
	return nil
}

// pixels answers point, in window space, in handle's pixels at its scale,
// and whether those are whole.
func pixels(handle win32.Window, point platform.Point) (x, y int32, whole bool) {
	scale := float64(win32.DPI(handle)) / win32.DefaultDPI
	x, wholeX := wholeNumber(float64(point.X) * scale)
	y, wholeY := wholeNumber(float64(point.Y) * scale)
	return x, y, wholeX && wholeY
}

// wholeNumber answers v rounded, and whether v is that whole number, a
// float32's error aside.
func wholeNumber(v float64) (int32, bool) {
	rounded := math.Round(v)
	return int32(rounded), math.Abs(v-rounded) <= wholeTolerance
}
