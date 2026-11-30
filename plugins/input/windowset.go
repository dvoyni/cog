package input

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// windowSet is a set of windows.
type windowSet struct {
	// windows holds each of them once.
	windows []platform.Window
}

// contains answers whether window is in the set.
func (s *windowSet) contains(window platform.Window) bool { return slices.Contains(s.windows, window) }

// set puts window in the set, or, when contained is false, takes it out.
func (s *windowSet) set(window platform.Window, contained bool) {
	index := slices.Index(s.windows, window)
	switch {
	case contained && index < 0:
		s.windows = append(s.windows, window)
	case !contained && index >= 0:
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
