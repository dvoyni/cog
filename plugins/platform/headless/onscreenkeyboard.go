package headless

import (
	"sync"

	"github.com/dvoyni/cog/plugins/platform"
)

// OnScreenKeyboard is a platform.OnScreenKeyboardSocket without an operating
// system: it opens over any window it is shown in, records the field it was
// last shown beside there until it is hidden, which a test reads with
// ShownField, and covers the area a test sets with SetCoveredArea while it is
// shown. platform calls it from whichever job holds its resource; a test may
// call ShownField and SetCoveredArea from any goroutine.
type OnScreenKeyboard struct {
	mutex sync.Mutex
	// shownFields holds the field the keyboard was last shown beside in each
	// window it is shown in.
	shownFields map[platform.Window]platform.Rect
	// coveredAreas holds the area a test set for each window, covered while
	// the keyboard is shown there.
	coveredAreas map[platform.Window]platform.Rect
}

// NewOnScreenKeyboard answers a headless on-screen keyboard, shown in no
// window and covering nothing, for a test's plugin to bind to
// platform.OnScreenKeyboardSocket.
func NewOnScreenKeyboard() *OnScreenKeyboard {
	return &OnScreenKeyboard{
		shownFields:  map[platform.Window]platform.Rect{},
		coveredAreas: map[platform.Window]platform.Rect{},
	}
}

// Show records field as the one the keyboard is shown beside in window, and
// answers true: a headless keyboard always opens.
func (k *OnScreenKeyboard) Show(window platform.Window, field platform.Rect) bool {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.shownFields[window] = field
	return true
}

// Hide records the keyboard hidden in window.
func (k *OnScreenKeyboard) Hide(window platform.Window) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	delete(k.shownFields, window)
}

// CoveredArea answers the area a test set for window while the keyboard is
// shown there, and the empty Rect while it is not.
func (k *OnScreenKeyboard) CoveredArea(window platform.Window) platform.Rect {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	if _, shown := k.shownFields[window]; !shown {
		return platform.Rect{}
	}
	return k.coveredAreas[window]
}

// SetCoveredArea sets the area the keyboard covers in window while it is
// shown there, as a system's keyboard tells its size; it is kept when the
// keyboard is hidden, for the next Show.
func (k *OnScreenKeyboard) SetCoveredArea(window platform.Window, area platform.Rect) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	k.coveredAreas[window] = area
}

// ShownField answers the field the keyboard was last shown beside in window,
// and whether it is shown there, not hidden since.
func (k *OnScreenKeyboard) ShownField(window platform.Window) (platform.Rect, bool) {
	k.mutex.Lock()
	defer k.mutex.Unlock()
	field, shown := k.shownFields[window]
	return field, shown
}
