//go:build amd64 || arm64

package platformnative

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/appkit"
)

// appKitCursorShapes is the binding's cursor of each platform.CursorShape.
var appKitCursorShapes = [...]appkit.CursorShape{
	platform.CursorShapeDefault:                  appkit.CursorArrow,
	platform.CursorShapePointer:                  appkit.CursorPointingHand,
	platform.CursorShapeText:                     appkit.CursorIBeam,
	platform.CursorShapeCrosshair:                appkit.CursorCrosshair,
	platform.CursorShapeMove:                     appkit.CursorMove,
	platform.CursorShapeResizeNorthSouth:         appkit.CursorResizeNorthSouth,
	platform.CursorShapeResizeEastWest:           appkit.CursorResizeEastWest,
	platform.CursorShapeResizeNorthwestSoutheast: appkit.CursorResizeNorthwestSoutheast,
	platform.CursorShapeResizeNortheastSouthwest: appkit.CursorResizeNortheastSouthwest,
	platform.CursorShapeNotAllowed:               appkit.CursorNotAllowed,
	platform.CursorShapeWait:                     appkit.CursorWait,
}

// appKitCursor is a window's cursor: as asked, the mode the plugin holds in
// force, and while it holds Confined, the size of the content it keeps the
// pointer in.
type appKitCursor struct {
	request                       platform.CursorRequest
	held                          platform.CursorMode
	confinedWidth, confinedHeight float64
}

// cursorOf answers the cursor request shows: its shape's, invisible where
// it is hidden, and the arrow's for a shape platform does not name.
func cursorOf(request platform.CursorRequest) appkit.Cursor {
	shape := appkit.CursorArrow
	if int(request.Shape) < len(appKitCursorShapes) {
		shape = appKitCursorShapes[request.Shape]
	}
	return appkit.ShapeCursor(shape, request.Hidden)
}

// SetCursor has window's content show cursor's shape, or an invisible
// cursor where it is hidden, as the pointer enters it, and at once where the
// pointer is in it. Its mode is held from the end of the next pump, which
// follows at once.
func (w appKitWindows) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("platformnative: setting the cursor of %v, which is not open", window)
	}
	open := &state.windows[index]
	open.cursor.request = cursor
	shown := cursorOf(cursor)
	open.native.SetCursor(shown)
	if open.tag == state.pointer {
		shown.Show()
	}
	return nil
}

// EffectiveCursorMode answers the mode the plugin holds in force in window:
// Normal while it lacks the focus, and for Confined where macOS lacks
// mouseConfinementRect.
func (w appKitWindows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	state := &w.plugin.native
	if index := state.find(window); index >= 0 {
		return state.windows[index].cursor.held
	}
	return platform.CursorModeNormal
}

// SetCursorPosition warps the cursor to position in window's content, which
// makes no pointer move, allocating once.
func (w appKitWindows) SetCursorPosition(window platform.Window, position platform.Point) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return fmt.Errorf("platformnative: moving the cursor in %v, which is not open", window)
	}
	if err := state.windows[index].native.Warp(float64(position.X), float64(position.Y)); err != nil {
		return fmt.Errorf("platformnative: moving the cursor: %w", err)
	}
	return nil
}

// followPointer follows the window the pointer is in through event, which
// the pump read, where it is the pointer entering or leaving one of the
// windows, and shows the cursor asked for the window it entered.
func (state *nativeState) followPointer(event uintptr) {
	crossed, entered, isCrossing := appkit.EventCrossing(event)
	if !isCrossing {
		return
	}
	for _, open := range state.windows {
		if !open.native.Is(crossed) {
			continue
		}
		switch {
		case entered:
			state.pointer = open.tag
			cursorOf(open.cursor.request).Show()
		case state.pointer == open.tag:
			state.pointer = 0
		}
		return
	}
}

// inForce answers the mode open's cursor is to be held in now: the one asked
// while open has the focus as last reported, but for Confined where macOS
// cannot confine, and Normal otherwise.
func (open *appKitWindow) inForce() platform.CursorMode {
	mode := open.cursor.request.Mode
	if mode == platform.CursorModeNormal && open.cursor.held == platform.CursorModeNormal {
		return platform.CursorModeNormal
	}
	if !open.reported.focused || mode == platform.CursorModeConfined && !appkit.CanConfine() {
		return platform.CursorModeNormal
	}
	return mode
}

// holdCursors holds each window's cursor in the mode in force now, at the
// end of a pump, as the focus or a request changed it: it first lets go of
// every mode no longer in force, so that a lock moving from one window to
// another is let go before it is taken, then takes every mode come in force,
// and confines anew a confined window whose content was resized.
func (state *nativeState) holdCursors() {
	for index := range state.windows {
		if open := &state.windows[index]; open.inForce() != open.cursor.held {
			open.releaseCursor()
		}
	}
	for index := range state.windows {
		open := &state.windows[index]
		mode := open.inForce()
		switch {
		case mode == platform.CursorModeConfined && (open.cursor.held != mode || open.resized()):
			open.cursor.confinedWidth, open.cursor.confinedHeight = open.native.Confine()
		case mode == platform.CursorModeLocked && open.cursor.held != mode:
			open.native.Lock()
		}
		open.cursor.held = mode
	}
}

// resized answers whether open's content is no longer the size its held
// confinement covers.
func (open *appKitWindow) resized() bool {
	width, height := open.native.ContentSize()
	return width != open.cursor.confinedWidth || height != open.cursor.confinedHeight
}

// releaseCursor lets go of the mode open holds, as the mode leaves force or
// before the window closes.
func (open *appKitWindow) releaseCursor() {
	switch open.cursor.held {
	case platform.CursorModeConfined:
		open.native.Unconfine()
	case platform.CursorModeLocked:
		appkit.Unlock()
	}
	open.cursor.held = platform.CursorModeNormal
}
