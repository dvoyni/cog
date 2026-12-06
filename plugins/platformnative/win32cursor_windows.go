//go:build amd64 || arm64

package platformnative

import (
	"errors"
	"fmt"
	"math"

	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// cursorState is what Windows's window system holds of the cursor across its
// windows: the window the pointer is in, the window the cursor is held to,
// whether the mouse's raw input goes to it, and the time of the last warp
// while the motion it queued may still arrive.
type cursorState struct {
	// pointer is the window the pointer last entered, zero once it left.
	pointer win32.Window
	// held is the window with the focus whose cursor is held as its
	// request's mode asks, Confined or Locked, which is so in force; zero
	// while none is.
	held win32.Window
	// raw is whether the mouse's raw input goes to held, while it is locked.
	raw bool
	// warped is whether a warp's motion may still arrive, and warpTime its
	// time, as a message's counts it.
	warped   bool
	warpTime uint32
}

// cursorShapeResources is the system's cursor of each of platform's shapes.
var cursorShapeResources = [...]win32.CursorResource{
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

// cursorShapes is the handle of each shape's cursor, loaded as it is first
// shown, since the system's cursors are shared and never destroyed. It is
// used on the main thread alone.
var cursorShapes [len(cursorShapeResources)]win32.Cursor

// errCursorWindowNotOpen is what SetCursorPosition answers for a window not
// open.
var errCursorWindowNotOpen = errors.New("platformnative: moving the cursor in a window not open")

// SetCursor keeps cursor for window, which shows as the pointer enters it, at
// once if the pointer is in it, and holds the cursor as its mode asks while
// window has the focus: Confined to its client area, Locked to its centre,
// hidden, with the mouse's raw input reported as its motion. Normal lets it
// go. It answers why Windows refused the hold, which leaves Normal in force.
func (w win32Windows) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return nil
	}
	state.windows[index].cursor = cursor
	err := state.holdCursor()
	state.showCursor()
	return err
}

// EffectiveCursorMode answers the mode window's request asks while the cursor
// is held to window as it asks, and Normal otherwise: while window lacks the
// focus, and where Windows refused the hold.
func (w win32Windows) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 || state.windows[index].handle != state.cursor.held {
		return platform.CursorModeNormal
	}
	return state.windows[index].cursor.Mode
}

// SetCursorPosition moves the cursor to position in window, in window space
// at the window's scale, and drops the pointer moves Windows queued for the
// plugin's windows until then, the warp's own among them. It answers why
// Windows could not move it.
func (w win32Windows) SetCursorPosition(window platform.Window, position platform.Point) error {
	state := &w.plugin.native
	index := state.find(window)
	if index < 0 {
		return errCursorWindowNotOpen
	}
	handle := state.windows[index].handle
	scale := float64(win32.DPI(handle)) / win32.DefaultDPI
	if err := win32.SetCursorPosition(handle, int32(math.Round(float64(position.X)*scale)), int32(math.Round(float64(position.Y)*scale))); err != nil {
		return fmt.Errorf("platformnative: moving the cursor: %w", err)
	}
	state.cursor.warped = true
	state.cursor.warpTime = win32.TickCount()
	return nil
}

// receiveCursor is the window procedure's part for the cursor, for the window
// at index in state's windows: it answers WM_SETCURSOR over the client area
// with the window's cursor, the pointer then in the window, forgets the
// pointer at its leave, drops a move a warp queued, and keeps for Pump a
// move and a mouse's raw motion; the focus, moves and resizes the cursor's
// hold follows receiveMessage keeps already. It answers what it answers Windows, and false where
// Windows answers by default.
func (state *nativeState) receiveCursor(index int, message uint32, wParam, lParam uintptr) (answer uintptr, answered bool) {
	handle := state.windows[index].handle
	switch message {
	case win32.MessageSetCursor:
		if lParam&0xFFFF != win32.HitClient {
			return 0, false
		}
		state.cursor.pointer = handle
		win32.SetCursor(state.shownCursor(index))
		return 1, true
	case win32.MessageMouseLeave:
		if state.cursor.pointer == handle {
			state.cursor.pointer = 0
		}
	case win32.MessageMouseMove:
		if state.cursor.warped {
			if int32(win32.MessageTime()-state.cursor.warpTime) <= 0 {
				return 0, true
			}
			state.cursor.warped = false
		}
		state.received = append(state.received, receivedMessage{window: state.windows[index].window, message: message, wParam: wParam, lParam: lParam})
	case win32.MessageInput:
		if raw := win32.ReadRawMouse(lParam); raw != nil {
			state.receiveRawMouse(handle, raw)
		}
	}
	return 0, false
}

// receiveRawMouse keeps for Pump the motion of raw, the mouse's raw input
// Windows sent to handle, a window open, where the mouse reports its motion.
func (state *nativeState) receiveRawMouse(handle win32.Window, raw *win32.RawMouse) {
	index := state.findHandle(handle)
	x, y, relative := raw.Motion()
	if index < 0 || !relative || x == 0 && y == 0 {
		return
	}
	state.received = append(state.received, receivedMessage{window: state.windows[index].window, message: win32.MessageInput, wParam: uintptr(uint32(x)), lParam: uintptr(uint32(y))})
}

// pumpCursor decodes received, a message Pump took, for the cursor: a raw
// motion of the window the cursor is locked to is its pointer move by that
// motion, in window space at its scale. It answers whether received is a
// change of the focus, a move or a resize, after which the hold follows the
// focus.
func (state *nativeState) pumpCursor(received receivedMessage) (refocus bool) {
	switch received.message {
	case win32.MessageSetFocus, win32.MessageKillFocus, win32.MessageWindowPositionChanged:
		return true
	case win32.MessageInput:
		index := state.find(received.window)
		if index < 0 || state.windows[index].handle != state.cursor.held || state.windows[index].cursor.Mode != platform.CursorModeLocked {
			return false
		}
		scale := float32(win32.DPI(state.cursor.held)) / win32.DefaultDPI
		state.inputChanges = append(state.inputChanges, input.Change{
			Kind:         input.ChangePointerMove,
			Window:       received.window,
			PointerDelta: platform.Point{X: float32(int32(uint32(received.wParam))) / scale, Y: float32(int32(uint32(received.lParam))) / scale},
		})
	}
	return false
}

// holdCursor holds the cursor as the request of the foreground window asks,
// where it is one of state's: to its client area on the screen as it is now
// for Confined, and to its centre for Locked, with the mouse's raw input sent
// to it. It lets the cursor go otherwise, as it does a window shown nowhere,
// such as a minimized one. It answers why Windows refused the hold, which it
// then lets go.
func (state *nativeState) holdCursor() error {
	foreground := win32.ForegroundWindow()
	index := state.findHandle(foreground)
	if index < 0 || state.windows[index].cursor.Mode == platform.CursorModeNormal {
		state.releaseCursor()
		return nil
	}
	area := win32.ClientRectangle(foreground)
	if area.Right <= area.Left || area.Bottom <= area.Top {
		state.releaseCursor()
		return nil
	}
	if state.cursor.held != foreground {
		state.releaseCursor()
	}
	locked := state.windows[index].cursor.Mode == platform.CursorModeLocked
	if locked {
		x, y := (area.Left+area.Right)/2, (area.Top+area.Bottom)/2
		area = win32.Rectangle{Left: x, Top: y, Right: x + 1, Bottom: y + 1}
	}
	if err := win32.ClipCursor(area); err != nil {
		state.releaseCursor()
		return fmt.Errorf("platformnative: holding the cursor to a window: %w", err)
	}
	state.cursor.held = foreground
	if locked != state.cursor.raw {
		var err error
		if locked {
			err = win32.RegisterRawMouse(foreground)
		} else {
			err = win32.UnregisterRawMouse()
		}
		if err != nil {
			state.releaseCursor()
			return fmt.Errorf("platformnative: taking the mouse's raw input: %w", err)
		}
		state.cursor.raw = locked
	}
	return nil
}

// releaseCursor lets the cursor go, and the mouse's raw input with it, if
// state holds it.
func (state *nativeState) releaseCursor() {
	if state.cursor.held == 0 {
		return
	}
	win32.ReleaseCursor()
	if state.cursor.raw {
		_ = win32.UnregisterRawMouse()
		state.cursor.raw = false
	}
	state.cursor.held = 0
}

// forgetCursor lets the cursor go if it is held to handle, a window going
// away, and forgets the pointer in it.
func (state *nativeState) forgetCursor(handle win32.Window) {
	if state.cursor.held == handle {
		state.releaseCursor()
	}
	if state.cursor.pointer == handle {
		state.cursor.pointer = 0
	}
}

// showCursor shows the cursor of the window the pointer is in, if it is one
// of state's.
func (state *nativeState) showCursor() {
	if index := state.findHandle(state.cursor.pointer); index >= 0 {
		win32.SetCursor(state.shownCursor(index))
	}
}

// shownCursor answers the cursor the window at index in state's windows
// shows: none while its request hides it or it is locked, and its shape's
// otherwise.
func (state *nativeState) shownCursor(index int) win32.Cursor {
	opened := &state.windows[index]
	if opened.cursor.Hidden || opened.handle == state.cursor.held && opened.cursor.Mode == platform.CursorModeLocked {
		return 0
	}
	shape := opened.cursor.Shape
	if int(shape) >= len(cursorShapes) {
		shape = platform.CursorShapeDefault
	}
	if cursorShapes[shape] == 0 {
		cursorShapes[shape] = win32.LoadSystemCursor(cursorShapeResources[shape])
	}
	return cursorShapes[shape]
}
