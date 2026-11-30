package ui

import (
	"slices"

	"github.com/dvoyni/cog/plugins/platform"
)

// cursorShower is ui's private state of the cursor shapes it shows, each in place of the one
// asked for by others, which it puts back once no element gives its window a shape.
type cursorShower struct {
	shown []shownCursorShape
}

// show shows foundShapes, one a window, through manager, and puts those of the windows with
// none back. A window's shape that is another than the one ui shows was asked for by
// others meanwhile: it is what is put back later, or stays.
func (s *cursorShower) show(foundShapes []foundCursorShape, manager *platform.WindowManager) {
	s.shown = slices.DeleteFunc(s.shown, func(shown shownCursorShape) bool {
		if slices.ContainsFunc(foundShapes, func(found foundCursorShape) bool { return found.window == shown.window }) {
			return false
		}
		if current, isOpen := manager.RequestedCursorShape(shown.window); isOpen && current == shown.shape {
			manager.SetCursorShape(shown.window, shown.askedShape)
		}
		return true
	})
	for _, found := range foundShapes {
		current, isOpen := manager.RequestedCursorShape(found.window)
		if !isOpen {
			continue
		}
		index := slices.IndexFunc(s.shown, func(shown shownCursorShape) bool { return shown.window == found.window })
		if index < 0 {
			index = len(s.shown)
			s.shown = append(s.shown, shownCursorShape{window: found.window, shape: current, askedShape: current})
		}
		shown := &s.shown[index]
		if current != shown.shape {
			shown.askedShape = current
		}
		shown.shape = found.shape
		manager.SetCursorShape(found.window, found.shape)
	}
}

// shownCursorShape is the shape ui shows in window, and the last one asked for by others.
type shownCursorShape struct {
	window     platform.Window
	shape      platform.CursorShape
	askedShape platform.CursorShape
}

// foundCursorShape is the shape the elements give the cursor of window.
type foundCursorShape struct {
	window platform.Window
	shape  platform.CursorShape
}
