package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// hiddenPointers is HiddenPointers, the resource.
type hiddenPointers struct {
	// windows holds each window whose pointer is hidden, once.
	windows []platform.Window
}

// SetHidden hides or shows window's pointer, from the next ProcessInput run.
// A window may be hidden before it opens, and one that closes is hidden no
// more. The zero Window, which names none here, panics.
func (p *hiddenPointers) SetHidden(window platform.Window, hidden bool) {
	if window == (platform.Window{}) {
		panic("input: hiding or showing the pointer of the zero Window, which names none")
	}
	index := slices.Index(p.windows, window)
	switch {
	case hidden && index < 0:
		p.windows = append(p.windows, window)
	case !hidden && index >= 0:
		p.windows = slices.Delete(p.windows, index, index+1)
	}
}

// IsHidden answers whether window's pointer is hidden.
func (p *hiddenPointers) IsHidden(window platform.Window) bool {
	return slices.Contains(p.windows, window)
}

// forgetGone takes out each window that manager's window state, whose windows
// are known, does not know and its window request does not hold: it has closed.
func (p *hiddenPointers) forgetGone(manager *platform.WindowManager, known []platform.Window) {
	p.windows = slices.DeleteFunc(p.windows, func(window platform.Window) bool {
		_, requested := manager.Entry(window)
		return !requested && !slices.Contains(known, window)
	})
}
