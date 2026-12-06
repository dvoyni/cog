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
