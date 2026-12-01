package ui

import (
	"time"

	"github.com/dvoyni/cog/libs/m"
)

// textDrag is the left button's press on a text field that is edited, which selects up to where the
// pointer is moved for as long as the field holds the button.
type textDrag struct {
	// pressed is what the press selected, or where what it extended is selected from, and
	// clickCount how many clicks it is the last of, zero where there is no drag.
	pressed    textSelection
	clickCount int
	// hasMoved is whether the pointer was moved since.
	hasMoved bool
	// distancePast is how far the pointer last was past what shows of the text along the axis along
	// which that is moved, to the right or down where positive, and reached where along it the drag
	// had then got to in the text. Both are in units.
	distancePast float32
	reached      float32
}

// reach answers where the drag gets to along the axis along which the text is moved, of which from start
// on as much as length shows, with the pointer at place along it in the text, timePassed later. While the
// pointer is past either end of that the drag goes on by itself from there, as far as it is past it in
// scrollTime.
func (drag *textDrag) reach(place, start, length float32, timePassed, scrollTime time.Duration) float32 {
	inside := m.Clamp(place, start, start+length)
	distancePast := place - inside
	if distancePast*drag.distancePast <= 0 {
		drag.reached = inside
	}
	drag.distancePast = distancePast
	drag.reached += distancePast * float32(timePassed.Seconds()/scrollTime.Seconds())
	return drag.reached
}
