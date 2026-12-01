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
	// isOn is whether the pointer was moved.
	isOn bool
	// past is how far the pointer last was past a side of the field's content box, to the right
	// where positive, and reachedX where the drag had then got to, from the left of the content box
	// with the text not scrolled. Both are in units.
	past     float32
	reachedX float32
}

// reach answers where the drag gets to with the pointer at point, timePassed later, both from the
// top left of the field's content box, which is width wide, its text moved by scroll to the left in
// the one and not in the other. While the pointer is past a side the drag goes on from there.
func (drag *textDrag) reach(point m.Vec2, width, scroll float32, timePassed time.Duration) m.Vec2 {
	inside := m.Clamp(point.X, 0, width)
	past := point.X - inside
	if past*drag.past <= 0 {
		drag.reachedX = inside + scroll
	}
	drag.past = past
	drag.reachedX += past * float32(timePassed.Seconds()/textDragScrollTime.Seconds())
	return m.Vec2{X: drag.reachedX, Y: point.Y}
}
