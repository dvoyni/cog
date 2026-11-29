package canvas

import "github.com/dvoyni/cog/libs/m"

// NarrowOptions is what CommandList.Narrowed gives every entry recorded into
// the list it answers.
type NarrowOptions struct {
	// Layer and Order replace each entry's own sort key, zero as any other
	// value does.
	Layer int32
	Order int32
	// Clip is a rectangle of the world each entry's own Clip is intersected
	// with, zero meaning none. An entry the two leave no area, since they do
	// not overlap, draws nothing.
	Clip m.Rect
}

// narrowEntry writes over layer, order and clip, an entry's record's, as the
// options narrow it.
func (o NarrowOptions) narrowEntry(layer, order *int32, clip *m.Rect) {
	*layer = o.Layer
	*order = o.Order
	*clip = intersectClips(o.Clip, *clip)
}

// intersectClips answers the clip holding what both first and second hold, a
// zero one holding everything.
func intersectClips(first, second m.Rect) m.Rect {
	if first == (m.Rect{}) {
		return second
	}
	if second == (m.Rect{}) {
		return first
	}
	// Rectangles that miss intersect in the zero one, which has no area.
	intersection, _ := first.Intersection(second)
	if intersection.Width == 0 || intersection.Height == 0 {
		// The zero one would mean no clip, so clips that hold nothing
		// together leave another of no area.
		return m.Rect{X: 1, Y: 1}
	}
	return intersection
}
