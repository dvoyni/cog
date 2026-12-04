package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// hiddenPointers is HiddenPointers, the resource: the windows whose pointer is
// hidden.
type hiddenPointers struct {
	windowSet
}

// SetHidden hides or shows window's pointer, from the next ProcessInput run.
// A window may be hidden before it opens, and one that closes is hidden no
// more. The zero Window, which names none here, panics.
func (p *hiddenPointers) SetHidden(window platform.Window, hidden bool) {
	if window == (platform.Window{}) {
		panic("input: hiding or showing the pointer of the zero Window, which names none")
	}
	p.set(window, hidden)
}

// IsHidden answers whether window's pointer is hidden.
func (p *hiddenPointers) IsHidden(window platform.Window) bool {
	return slices.Contains(p.windows, window)
}
