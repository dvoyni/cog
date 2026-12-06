//go:build amd64 || arm64

package platformnative

import "github.com/dvoyni/cog/plugins/platform"

// PerformClose clicks the close button of window's NSWindow, as the user
// does, and answers false where window is not open in p.
func PerformClose(p *Plugin, window platform.Window) bool {
	index := p.native.find(window)
	if index >= 0 {
		p.native.windows[index].native.PerformClose()
	}
	return index >= 0
}
