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
