//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// mouseState is what Windows's window system holds of the mouse across its
// windows: the window the pointer is in, the one tracker of it the cursor's
// shape follows as well, and the buttons held while a window captures the
// mouse.
type mouseState struct {
	// pointer is the window the pointer last entered, zero once it left.
	pointer win32.Window
	// capture is the window capturing the mouse while buttons are held, the
	// one they went down in, and buttons those buttons, a bit for each from
	// KeyMouseLeft's.
	capture win32.Window
	buttons uint8
}

// isMouseMessage answers whether message is one of the mouse's that
// receiveMessage buffers for pumpMouse: a button's, a wheel's, the
// pointer's leave and the loss of the capture. The pointer's move is
// receiveCursor's to buffer, as a warp's own move is dropped.
func isMouseMessage(message uint32) bool {
	switch message {
	case win32.MessageMouseLeave, win32.MessageCaptureChanged,
		win32.MessageLeftButtonDown, win32.MessageLeftButtonUp,
		win32.MessageRightButtonDown, win32.MessageRightButtonUp,
		win32.MessageMiddleButtonDown, win32.MessageMiddleButtonUp,
		win32.MessageExtraButtonDown, win32.MessageExtraButtonUp,
		win32.MessageMouseWheel, win32.MessageMouseHorizontalWheel:
		return true
	}
	return false
}

// pumpMouse decodes received, a message Pump took, for the input source, as
// SDL reads the mouse:
//   - a move into a window the pointer is not in is its enter there, after
//     the leave of the window it was in, and has Windows track its leave;
//   - a move is the pointer's, but in a window whose cursor is locked, which
//     moves by the mouse's raw motion alone;
//   - a leave of the window the pointer is in is its leave, unless the
//     window captures the mouse, whose leave waits until the capture ends;
//   - a button's going down or up is its key's press or release, with the
//     modifiers in force as the window procedure received it, the first
//     press capturing the mouse to its window, so a drag outside it is
//     still reported there, and the last release ending the capture;
//   - a wheel's turn is a scroll in lines, Y toward the user, with the
//     modifiers in force, a turn of one wheel joining the other's just
//     before it at the same place, the two Windows splits a diagonal scroll
//     into;
//   - the capture taken by another window ends it.
//
// Positions are in window space, the client area's pixels divided by the
// window's scale last reported.
func (state *nativeState) pumpMouse(received receivedMessage) {
	if received.message != win32.MessageMouseMove && !isMouseMessage(received.message) {
		return
	}
	opened := &state.windows[state.find(received.window)]
	mouse := &state.mouse
	switch received.message {
	case win32.MessageMouseMove:
		position := opened.windowPoint(win32.MessagePoint(received.lParam))
		if mouse.pointer != opened.handle {
			state.leavePointer()
			mouse.pointer = opened.handle
			trackLeave(opened.handle)
			state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangePointerEnter, Window: opened.window, Position: position})
			return
		}
		if opened.handle == state.cursor.held && opened.cursor.Mode == platform.CursorModeLocked {
			return
		}
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangePointerMove, Window: opened.window, Position: position})
	case win32.MessageMouseLeave:
		if mouse.pointer == opened.handle && mouse.capture != opened.handle {
			state.leavePointer()
		}
	case win32.MessageCaptureChanged:
		if mouse.capture == opened.handle && win32.Window(received.lParam) != opened.handle {
			state.endCapture()
		}
	case win32.MessageMouseWheel, win32.MessageMouseHorizontalWheel:
		x, y := win32.MessagePoint(received.lParam)
		position := opened.windowPoint(win32.ScreenToClient(opened.handle, x, y))
		lines := float32(int16(received.wParam>>16)) / win32.WheelDelta
		var delta platform.Point
		if received.message == win32.MessageMouseWheel {
			delta.Y = -lines
		} else {
			delta.X = lines
		}
		state.scroll(input.Change{Kind: input.ChangeScroll, Window: opened.window, Position: position, ScrollDelta: delta, ScrollLines: true,
			Modifiers: state.keyboard.withLeftControl(received.modifiers, received.leftControl)})
	default:
		key, pressed := mouseButton(received.message, received.wParam)
		held := uint8(1) << (key - input.KeyMouseLeft)
		if pressed {
			if mouse.buttons == 0 {
				mouse.capture = opened.handle
				win32.SetCapture(opened.handle)
			}
			mouse.buttons |= held
		} else if mouse.buttons&held != 0 {
			mouse.buttons &^= held
			if mouse.buttons == 0 {
				win32.ReleaseCapture()
				state.endCapture()
			}
		}
		position := opened.windowPoint(win32.MessagePoint(received.lParam))
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangeKey, Window: opened.window, Key: key, Pressed: pressed, Position: position,
			Modifiers: state.keyboard.withLeftControl(received.modifiers, received.leftControl)})
	}
}

// mouseButton answers the key of the button message, a button's message
// wParam goes with, names, and whether it goes down.
func mouseButton(message uint32, wParam uintptr) (key input.Key, pressed bool) {
	switch message {
	case win32.MessageLeftButtonDown, win32.MessageLeftButtonUp:
		key = input.KeyMouseLeft
	case win32.MessageRightButtonDown, win32.MessageRightButtonUp:
		key = input.KeyMouseRight
	case win32.MessageMiddleButtonDown, win32.MessageMiddleButtonUp:
		key = input.KeyMouseMiddle
	default:
		key = input.KeyMouse4
		if uint16(wParam>>16) == win32.ExtraButton2 {
			key = input.KeyMouse5
		}
	}
	pressed = message == win32.MessageLeftButtonDown || message == win32.MessageRightButtonDown ||
		message == win32.MessageMiddleButtonDown || message == win32.MessageExtraButtonDown
	return key, pressed
}

// scroll appends scroll to the input source's changes, or joins it to the
// scroll just before it, where that one is the same window's at the same
// place with the same modifiers, and each turned one wheel, another.
func (state *nativeState) scroll(scroll input.Change) {
	if last := len(state.inputChanges) - 1; last >= 0 {
		before := &state.inputChanges[last]
		if before.Kind == input.ChangeScroll && before.Window == scroll.Window && before.Position == scroll.Position && before.Modifiers == scroll.Modifiers &&
			(before.ScrollDelta.X == 0 && scroll.ScrollDelta.Y == 0 || before.ScrollDelta.Y == 0 && scroll.ScrollDelta.X == 0) {
			before.ScrollDelta.X += scroll.ScrollDelta.X
			before.ScrollDelta.Y += scroll.ScrollDelta.Y
			return
		}
	}
	state.inputChanges = append(state.inputChanges, scroll)
}

// leavePointer reports the pointer's leave of the window it is in, if it is
// in one, and forgets it there.
func (state *nativeState) leavePointer() {
	if index := state.findHandle(state.mouse.pointer); index >= 0 {
		state.inputChanges = append(state.inputChanges, input.Change{Kind: input.ChangePointerLeave, Window: state.windows[index].window})
	}
	state.mouse.pointer = 0
}

// endCapture forgets the capture and the buttons held, and has Windows
// track the pointer's leave of the window it is in again, the leave it
// waited for during the capture posted at once where the pointer is gone.
func (state *nativeState) endCapture() {
	state.mouse.capture, state.mouse.buttons = 0, 0
	if state.mouse.pointer != 0 {
		trackLeave(state.mouse.pointer)
	}
}

// forgetMouse forgets the pointer in handle, a window going away, and its
// capture of the mouse, which Windows ends as it destroys the window.
func (state *nativeState) forgetMouse(handle win32.Window) {
	if state.mouse.pointer == handle {
		state.mouse.pointer = 0
	}
	if state.mouse.capture == handle {
		state.mouse.capture, state.mouse.buttons = 0, 0
	}
}

// trackLeave has Windows tell the pointer's leave of handle, unless handle
// is hidden: the pointer is never over a hidden window, and Windows would
// tell its leave at once.
func trackLeave(handle win32.Window) {
	if win32.IsVisible(handle) {
		win32.TrackLeave(handle)
	}
}

// windowPoint answers x and y, a point in opened's client area in pixels, in
// window space, at the scale last reported.
func (opened *win32Window) windowPoint(x, y int32) platform.Point {
	scale := opened.reported.sizes.scale
	return platform.Point{X: float32(x) / scale, Y: float32(y) / scale}
}
