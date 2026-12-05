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
	// pointer is out of play.
	inside bool
	// hidden is whether HiddenPointers held the window at the last run.
	hidden bool
	// fingerMouse is whether FingerMice held the window at the last run, and
	// fingerDown whether a finger is down: KeyMouseLeft went down in the
	// window as touch, or was held as the finger mouse was turned on with the
	// mouse over it, and has not been released since.
	fingerMouse bool
	fingerDown  bool
	// kind is what drove the pointer last, which a finger mouse turned on or
	// off sets.
	kind PointerKind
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

// isInside answers whether the pointer is over its window and in play: not
// hidden, nor driven last by touch with its finger up.
func (p *windowPointer) isInside() bool {
	return p.inside && !p.hidden && !(p.kind == PointerKindTouch && !p.fingerDown)
}

// drive makes change, a pointer change or a mouse button's, what drove the
// pointer last, as touch when the window's mouse is a finger mouse.
func (p *windowPointer) drive(change *Change) {
	if p.fingerMouse {
		change.PointerKind = PointerKindTouch
	}
	p.kind = change.PointerKind
}
