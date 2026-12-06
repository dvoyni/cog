//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// Native answers window's NSWindow, for the driver to act on as the user
// does and to read what AppKit shows, and false where window is not open in
// p.
func Native(p *Plugin, window platform.Window) (appkit.Window, bool) {
	index := p.native.find(window)
	if index < 0 {
		return appkit.Window{}, false
	}
	return p.native.windows[index].native, true
}

// PostCrossing posts the pointer entering window's NSWindow, or leaving it
// where entered is false, as the window server tells it, and answers false
// where window is not open in p.
func PostCrossing(p *Plugin, window platform.Window, entered bool) bool {
	index := p.native.find(window)
	if index >= 0 {
		p.native.windows[index].native.PostCrossing(entered)
	}
	return index >= 0
}

// ShownCursor answers the shape of the cursor the application shows, and
// whether it is visible, read from the cursor itself, and false where it is
// none the plugin shows.
func ShownCursor() (shape platform.CursorShape, visible, known bool) {
	current := appkit.CurrentCursor()
	for shape, cursor := range appKitCursorShapes {
		switch current {
		case appkit.ShapeCursor(cursor, false):
			return platform.CursorShape(shape), true, true
		case appkit.ShapeCursor(cursor, true):
			return platform.CursorShape(shape), false, true
		}
	}
	return 0, false, false
}
