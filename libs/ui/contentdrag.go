package ui

import (
	"math"
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// pointerSpeedTime is how long ago the pointer's movement counts a third of what it counts now
// in its speed.
const pointerSpeedTime = 50 * time.Millisecond

// contentDrag is the left button's press on what areas of DragScroll hold, until its release,
// and the drag of one's content that comes of it.
type contentDrag[I, W comparable] struct {
	window W
	// areaIDs are those of such areas around what was pressed, the innermost first, none where
	// there is no press, and draggedID that of the one whose content is dragged.
	areaIDs   []I
	draggedID m.Maybe[I]
	// pressPoint is where the button was pressed, in the window's points.
	pressPoint m.Vec2
	speed      pointerSpeed
}

// press begins one, there being none, by a press at point of window on topmost, which may be
// nil, where an area of DragScroll is around that.
func (drag *contentDrag[I, W]) press[M, D, T any](window W, point m.Vec2, topmost *declaredElement[I, M, D, T]) {
	for area := topmost.findAreaAround(); area != nil; area = area.parent.findAreaAround() {
		if area.scrollsByDrag {
			id, _ := area.id.Get()
			drag.areaIDs = append(drag.areaIDs, id)
		}
	}
	drag.window = window
	drag.pressPoint = point
	drag.speed.point = point
}

// isHeldIn is whether there is one in window.
func (drag *contentDrag[I, W]) isHeldIn(window W) bool {
	return len(drag.areaIDs) > 0 && drag.window == window
}

// end ends it, if there is one.
func (drag *contentDrag[I, W]) end() {
	// No ID is kept.
	clear(drag.areaIDs)
	*drag = contentDrag[I, W]{areaIDs: drag.areaIDs[:0]}
}

// pointerSpeed is how fast a pointer moves, in its window's points, its latest movement
// counting the most.
type pointerSpeed struct {
	// point is where it last was.
	point m.Vec2
	// movement is how far it has moved since it first did, and seconds in how long, both
	// counting the less the longer ago.
	movement m.Vec2
	seconds  float32
}

// follow has the pointer be at point, timePassed later.
func (speed *pointerSpeed) follow(point m.Vec2, timePassed time.Duration) {
	movement := point.Sub(speed.point)
	speed.point = point
	if movement == (m.Vec2{}) && speed.movement == (m.Vec2{}) {
		// How long it was still tells nothing of how fast it then moves.
		return
	}
	kept := float32(math.Exp(-timePassed.Seconds() / pointerSpeedTime.Seconds()))
	speed.movement = speed.movement.MulS(kept).Add(movement)
	speed.seconds = speed.seconds*kept + float32(timePassed.Seconds())
}

// perSecond answers it, in points a second, zero where no time has passed.
func (speed *pointerSpeed) perSecond() m.Vec2 {
	if speed.seconds == 0 {
		return m.Vec2{}
	}
	return speed.movement.DivS(speed.seconds)
}
