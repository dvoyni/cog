package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// windowSet holds windows, each once, as HiddenPointers and FingerMice do.
type windowSet struct {
	windows []platform.Window
}

// set puts window in the set, or takes it out when in is false.
func (s *windowSet) set(window platform.Window, in bool) {
	index := slices.Index(s.windows, window)
	switch {
	case in && index < 0:
		s.windows = append(s.windows, window)
	case !in && index >= 0:
		s.windows = slices.Delete(s.windows, index, index+1)
	}
}

// forgetGone takes out each window that manager's window state, whose windows
// are known, does not know and its window request does not hold: it has closed.
func (s *windowSet) forgetGone(manager *platform.WindowManager, known []platform.Window) {
	s.windows = slices.DeleteFunc(s.windows, func(window platform.Window) bool {
		_, requested := manager.Entry(window)
		return !requested && !slices.Contains(known, window)
	})
}
