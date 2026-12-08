//go:build amd64 || arm64

package host

import (
	"sync"

	"github.com/dvoyni/cog/plugins/platform"
)

// coveredAreaState is the area the on-screen keyboard covers in the window
// open, in window space, and that window, as the pump last decoded them,
// under mutex: the pump writes it on the kernel's main thread, and platform
// reads it on any.
type coveredAreaState struct {
	mutex  sync.Mutex
	window platform.Window
	area   platform.Rect
}

// keyboardCoveredArea is the area the on-screen keyboard covers: one for the
// process, as the activity's window is.
var keyboardCoveredArea coveredAreaState

// read answers the area covered in window, and the empty Rect for another
// window.
func (s *coveredAreaState) read(window platform.Window) platform.Rect {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	if s.window != window {
		return platform.Rect{}
	}
	return s.area
}

// write records area as the area covered in window.
func (s *coveredAreaState) write(window platform.Window, area platform.Rect) {
	s.mutex.Lock()
	defer s.mutex.Unlock()
	s.window = window
	s.area = area
}
