//go:build amd64 || arm64

package platformnative

import (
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
