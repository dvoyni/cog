package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
)

// evenEdgeTolerance is how far apart, in a window's points, two edges that layout put at
// one place may lie, as arithmetic leaves them.
const evenEdgeTolerance = 0.05

// directedDistance is how far one rectangle is from another that focus may move to.
type directedDistance struct {
	// isInLine is whether the one's side faces the other's.
	isInLine bool
	// gap is how far apart they are: along the direction where they are in line, and
	// straight from one to the other where they are not.
	gap float32
	// offset is how far apart their middles are, across the direction.
	offset float32
}

// measureDirectedDistance answers how far to is from from in direction, and whether it lies
// that way at all. One in line may overlap from, but starts and ends past where from does,
// and one that is not is wholly past it.
func measureDirectedDistance(from, to m.Rect, direction NavigationAction) (directedDistance, bool) {
	along, isBackwards := direction.axis()
	fromStart, fromEnd := findSpan(from, along, isBackwards)
	toStart, toEnd := findSpan(to, along, isBackwards)
	if toStart <= fromStart+evenEdgeTolerance || toEnd <= fromEnd+evenEdgeTolerance {
		return directedDistance{}, false
	}
	across := axisX + axisY - along
	fromLow, fromHigh := findSpan(from, across, false)
	toLow, toHigh := findSpan(to, across, false)
	distance := directedDistance{
		gap:    max(toStart-fromEnd, 0),
		offset: findAbsolute((toLow+toHigh)-(fromLow+fromHigh)) / 2,
	}
	gapAcross := max(toLow-fromHigh, fromLow-toHigh)
	distance.isInLine = gapAcross < -evenEdgeTolerance
	if distance.isInLine {
		return distance, true
	}
	distance.gap = m.Vec2{X: distance.gap, Y: max(gapAcross, 0)}.Length()
	return distance, toStart >= fromEnd-evenEdgeTolerance
}

// measureStraightDistance answers how far to is from from, whichever way it lies.
func measureStraightDistance(from, to m.Rect) directedDistance {
	gapX := max(to.X-(from.X+from.Width), from.X-(to.X+to.Width), 0)
	gapY := max(to.Y-(from.Y+from.Height), from.Y-(to.Y+to.Height), 0)
	return directedDistance{gap: m.Vec2{X: gapX, Y: gapY}.Length(), offset: from.Center().Distance(to.Center())}
}

// isNearerThan is whether what lies at the distance is to be moved to rather than what lies
// at other: what is in line rather than what is not, then what is nearer, and of two as near
// the one whose middle is.
func (distance directedDistance) isNearerThan(other directedDistance) bool {
	if distance.isInLine != other.isInLine {
		return distance.isInLine
	}
	if findAbsolute(distance.gap-other.gap) > evenEdgeTolerance {
		return distance.gap < other.gap
	}
	return distance.offset < other.offset-evenEdgeTolerance
}

// findSpan answers where rect starts and ends along axis, counted from its far end where
// isBackwards.
func findSpan(rect m.Rect, axis axis, isBackwards bool) (start, end float32) {
	start = rect.X
	end = rect.X + rect.Width
	if axis == axisY {
		start = rect.Y
		end = rect.Y + rect.Height
	}
	if isBackwards {
		return -end, -start
	}
	return start, end
}

// findAbsolute answers value without its sign.
func findAbsolute(value float32) float32 {
	return float32(math.Abs(float64(value)))
}
