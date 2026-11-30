package input

import "github.com/dvoyni/cog/plugins/platform"

// windowPointer is the pointer as one window last saw it.
type windowPointer struct {
	window   platform.Window
	position platform.Point
	// placed is whether the pointer has entered or moved in the window, or
	// the pump moved its cursor, so position is where it was.
	placed bool
	// inside is whether the mouse is over the window, whether or not the
	// pointer is hidden.
	inside bool
	// hidden is whether HiddenPointers held the window at the last run.
	hidden bool
	// cursorMoveCount is how many of the pump's moves of the window's cursor
	// the pointer has followed.
	cursorMoveCount uint64
}

// move moves the pointer to position, and answers the motion from where it
// was: none for the first position in the window.
func (p *windowPointer) move(position platform.Point) platform.Point {
	var motion platform.Point
	if p.placed {
		motion = platform.Point{X: position.X - p.position.X, Y: position.Y - p.position.Y}
	}
	p.position = position
	p.placed = true
	return motion
}
