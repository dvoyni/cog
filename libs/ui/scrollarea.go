package ui

import "github.com/dvoyni/cog/libs/m"

// scrollArea is what an element that scrolls its content scrolls by, with what layout found
// of it. What is kept for an axis is indexed by it. Along one it does not scroll, its content
// is as long as its visible box, its content box as it lies in it, and is not moved. An element
// that has a scrollbar alone, and scrolls along neither, has one too.
type scrollArea[I comparable, M, D, T any] struct {
	// visualLength is what the visual asks for of the content box, and stripsLength, of a
	// grid, how long its strips are with their gaps, both in pixels.
	visualLength [2]float32
	stripsLength [2]float32
	// contentLength is how long the content is, in pixels, the visible box at least.
	contentLength [2]float32
	// position is how far the content is moved and furthest how far it can be, in units,
	// and drawnPosition is position as it is drawn, in pixels, whole ones where layout
	// keeps to them.
	position      [2]float32
	furthest      [2]float32
	drawnPosition [2]float32
	// scrollbars are those along each axis.
	scrollbars [2]scrollbar[I, M, D, T]
}

// settlePosition settles the position along an axis, kept being the one the area had, in
// units, and visibleLength the visible box's length, in pixels.
func (area *scrollArea[I, M, D, T]) settlePosition(axis axis, kept, visibleLength float32, scale pixelScale) {
	hiddenLength := area.contentLength[axis] - visibleLength
	if hiddenLength <= stickOutTolerance {
		// What fits but for arithmetic's hair has nowhere to go.
		hiddenLength = 0
	}
	area.furthest[axis] = hiddenLength / scale.pixelsPerUnit
	area.position[axis] = m.Clamp(kept, 0, area.furthest[axis])
	area.drawnPosition[axis] = scale.roundToNearestPixel(area.position[axis])
}

// canMove is whether the content, at position along an axis, can be moved on in the direction of
// distance's sign.
func (area *scrollArea[I, M, D, T]) canMove(axis axis, position, distance float32) bool {
	return distance < 0 && position > 0 || distance > 0 && position < area.furthest[axis]
}

// describePosition answers the position, in units.
func (area *scrollArea[I, M, D, T]) describePosition() m.Vec2 {
	return m.Vec2{X: area.position[axisX], Y: area.position[axisY]}
}
