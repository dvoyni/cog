//go:build amd64 || arm64

package platformnative_test

import (
	"errors"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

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
