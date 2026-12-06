//go:build amd64 || arm64

package platformnative_test

import (
	"errors"
	"math"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// Cross posts to window what Windows sends as the pointer enters it, the
// WM_SETCURSOR of its client area under a move, or what it posts as the
// pointer leaves a window tracking it, WM_MOUSELEAVE.
func (d *driver) Cross(window platform.Window, entered bool) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	if entered {
		return win32.PostMessage(handle, win32.MessageSetCursor, uintptr(handle), win32.HitClient|win32.MessageMouseMove<<16)
	}
	return win32.PostMessage(handle, win32.MessageMouseLeave, 0, 0)
}

// shownCursorResources is the system's cursor platformnative shows for each
// of platform's shapes.
var shownCursorResources = [...]win32.CursorResource{
	platform.CursorShapeDefault:                  win32.CursorArrow,
	platform.CursorShapePointer:                  win32.CursorHand,
	platform.CursorShapeText:                     win32.CursorIBeam,
	platform.CursorShapeCrosshair:                win32.CursorCross,
	platform.CursorShapeMove:                     win32.CursorSizeAll,
	platform.CursorShapeResizeNorthSouth:         win32.CursorSizeNS,
	platform.CursorShapeResizeEastWest:           win32.CursorSizeWE,
	platform.CursorShapeResizeNorthwestSoutheast: win32.CursorSizeNWSE,
	platform.CursorShapeResizeNortheastSouthwest: win32.CursorSizeNESW,
	platform.CursorShapeNotAllowed:               win32.CursorNo,
	platform.CursorShapeWait:                     win32.CursorWait,
}

// errUnknownCursor is what ShownCursor answers where the main thread shows a
// cursor none of platform's shapes is.
var errUnknownCursor = errors.New("the main thread shows a cursor of no shape of platform's")

// ShownCursor answers the cursor the main thread shows, which the plugin's
// windows set: the shape of the system's cursor it is, visible. While it
// shows none, which hides it, Windows keeps no shape, so the shape is the
// one the plugin keeps for the window the pointer is in, hidden.
func (d *driver) ShownCursor() (platform.CursorShape, bool, error) {
	cursor := win32.CurrentCursor()
	if cursor == 0 {
		return platformnative.PointerCursorShape(d.plugin), false, nil
	}
	for shape, resource := range shownCursorResources {
		if win32.LoadSystemCursor(resource) == cursor {
			return platform.CursorShape(shape), true, nil
		}
	}
	return 0, true, errUnknownCursor
}

// rawMotion is the mouse's raw input Motion makes, kept here so that making
// it allocates nothing.
var rawMotion win32.RawMouse

// errFractionalMotion is what Motion answers for a motion the mouse's raw
// input, in whole counts, cannot make at the window's scale.
var errFractionalMotion = platformtest.Unsupported("the mouse's raw motion is in whole pixels, which the motion asked is not at the window's scale")

// Motion makes the mouse's raw input moving by delta, in window space at
// window's scale, which Windows sends as WM_INPUT to a window the cursor is
// locked to, handed where the window procedure hands what it reads of one.
// The move to position, WM_MOUSEMOVE, is unsupported until cog#1289.
func (d *driver) Motion(window platform.Window, _, delta platform.Point) error {
	handle, open := platformnative.WindowHandle(d.plugin, window)
	if !open {
		return errNotOpen
	}
	scale := float64(win32.DPI(handle)) / win32.DefaultDPI
	x, y := float64(delta.X)*scale, float64(delta.Y)*scale
	if x != math.Trunc(x) || y != math.Trunc(y) {
		return errFractionalMotion
	}
	rawMotion.SetMotion(int32(x), int32(y))
	platformnative.ReceiveRawMouse(d.plugin, handle, &rawMotion)
	return errNoPointer
}
