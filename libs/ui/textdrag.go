package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// textDragScrollTime is about how long the line of a field whose text is dragged over takes to be
// moved as far as the pointer is past the field's side.
const textDragScrollTime = 200 * time.Millisecond

// textDrag is the left button's press on a text field that is edited, which selects up to where the
// pointer is moved for as long as the field holds the button.
type textDrag struct {
	// pressed is what the press selected, or where what it extended is selected from, and
	// clickCount how many clicks it is the last of, zero where there is no drag.
	pressed    textSelection
	clickCount int
	// hasMoved is whether the pointer was moved since.
	hasMoved bool
	// distancePast is how far the pointer last was past a side of the field's content box, to the
	// right where positive, and reachedX where the drag had then got to, from the left of the content
	// box with the text not scrolled. Both are in units.
	distancePast float32
	reachedX     float32
}

// reach answers where the drag gets to with the pointer at point, timePassed later: from the top left
// of the field's content box, which is width wide, as point is, but with its text not moved to the left
// by scroll. While the pointer is past a side the drag goes on by itself from there.
func (drag *textDrag) reach(point m.Vec2, width, scroll float32, timePassed time.Duration) m.Vec2 {
	inside := m.Clamp(point.X, 0, width)
	distancePast := point.X - inside
	if distancePast*drag.distancePast <= 0 {
		drag.reachedX = inside + scroll
	}
	drag.distancePast = distancePast
	drag.reachedX += distancePast * float32(timePassed.Seconds()/textDragScrollTime.Seconds())
	return m.Vec2{X: drag.reachedX, Y: point.Y}
}
