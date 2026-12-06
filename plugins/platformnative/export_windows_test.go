//go:build amd64 || arm64

package platformnative

import (
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platformnative/internal/win32"
)

// WindowHandle answers the handle of window, which p has open, and false
// when p has it not open.
func WindowHandle(p *Plugin, window platform.Window) (win32.Window, bool) {
	index := p.native.find(window)
	if index < 0 {
		return 0, false
	}
	return p.native.windows[index].handle, true
}

// KeyScancode answers the scancode Windows sends for key, an extended key's
// prefixed 0xE0, Pause's as Windows sends it, 0x45 unextended, and false for
// a key Windows has no scancode for.
func KeyScancode(key input.Key) (uint32, bool) {
	if key == input.KeyPause {
		return 0x45, true
	}
	if key >= input.KeyMouseLeft || keyScancodes[key] == 0 {
		return 0, false
	}
	return keyScancodes[key], true
}

// PointerCursorShape answers the cursor shape p keeps for the window the
// pointer is in, the default where it is in none of p's.
func PointerCursorShape(p *Plugin) platform.CursorShape {
	if index := p.native.findHandle(p.native.cursor.pointer); index >= 0 {
		return p.native.windows[index].cursor.Shape
	}
	return platform.CursorShapeDefault
}

// ReceiveRawMouse hands p raw, the mouse's raw input as Windows sends it to
// handle in WM_INPUT, where its window procedure hands what it reads of one.
func ReceiveRawMouse(p *Plugin, handle win32.Window, raw *win32.RawMouse) {
	p.native.receiveRawMouse(handle, raw)
}
