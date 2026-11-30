package ui

import "github.com/dvoyni/cog/libs/m"

// scrollArea is what an element that scrolls its content scrolls by, with what layout found
// of it. What is kept for an axis is indexed by it. Along one it does not scroll, its content
// is as long as its visible box, its content box as it lies in it, and is not moved.
type scrollArea struct {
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
}

// settlePosition settles the position along an axis, kept being the one the area had, in
// units, and visibleLength the visible box's length, in pixels.
func (area *scrollArea) settlePosition(axis axis, kept, visibleLength float32, scale pixelScale) {
	hiddenLength := area.contentLength[axis] - visibleLength
	if hiddenLength <= stickOutTolerance {
		// What fits but for arithmetic's hair has nowhere to go.
		hiddenLength = 0
	}
	area.furthest[axis] = hiddenLength / scale.pixelsPerUnit
	area.position[axis] = m.Clamp(kept, 0, area.furthest[axis])
	area.drawnPosition[axis] = scale.roundToNearest(area.position[axis] * scale.pixelsPerUnit)
}

// keptPosition answers the position, in units.
func (area *scrollArea) keptPosition() m.Vec2 {
	return m.Vec2{X: area.position[axisX], Y: area.position[axisY]}
}

// hasHiddenContent is whether there is somewhere to scroll to.
func (area *scrollArea) hasHiddenContent() bool {
	return area.furthest != [2]float32{}
}
