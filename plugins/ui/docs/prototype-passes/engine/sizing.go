package engine

import "math"

const unknown = -1

var infinite = float32(math.Inf(1))

// up rounds a length up to a whole pixel, as everything from an author or from
// content does.
func (t *Tree[I, M, D, T]) up(v float32) float32 {
	if t.FloatingPointPosition {
		return v
	}
	// Adding zero turns a negative zero into zero.
	return float32(math.Ceil(float64(v)-0.001)) + 0
}

// down rounds a centring offset down.
func (t *Tree[I, M, D, T]) down(v float32) float32 {
	if t.FloatingPointPosition {
		return v
	}
	return float32(math.Floor(float64(v) + 0.001))
}

func (t *Tree[I, M, D, T]) pixels(logical float32) float32 { return t.up(logical * t.Scale) }

// resolve is a length against a containing size: its share where one is given
// and the containing size is known, else its exact value.
func (t *Tree[I, M, D, T]) resolve(l length, containing float32) (float32, bool) {
	if l.share.set && containing >= 0 {
		return t.up(l.share.number * containing), true
	}
	if l.pixels.set {
		return t.pixels(l.pixels.number), true
	}
	return 0, false
}

// own is the size the author gave e on an axis, or unknown.
func (t *Tree[I, M, D, T]) own(e *Element[I, M, D, T], axis Axis, containing float32) float32 {
	if v, ok := t.resolve(e.size[axis], containing); ok {
		return max(v, 0)
	}
	return unknown
}

func (e *Element[I, M, D, T]) sized(axis Axis) bool {
	return e.size[axis].pixels.set || e.size[axis].share.set
}

func (t *Tree[I, M, D, T]) paddingSides(e *Element[I, M, D, T], axis Axis, own float32) (start, end float32) {
	start, _ = t.resolve(e.padding[axis][0], own)
	end, _ = t.resolve(e.padding[axis][1], own)
	return start, end
}

func (t *Tree[I, M, D, T]) padding(e *Element[I, M, D, T], axis Axis, own float32) float32 {
	start, end := t.paddingSides(e, axis, own)
	return start + end
}

func (t *Tree[I, M, D, T]) gapOf(e *Element[I, M, D, T], axis Axis, content float32) float32 {
	v, _ := t.resolve(e.gap[axis], content)
	return v
}

// limits is what a side is held within against a containing size. An author's
// minimum beats an author's maximum, which beats the content's minimum, and
// an author's size beats the content's minimum too.
func (t *Tree[I, M, D, T]) limits(e *Element[I, M, D, T], axis Axis, containing, own float32) (minimum, maximum float32) {
	authored := false
	if l := e.minimum[axis].pixels; l.set {
		minimum = t.pixels(l.number)
		authored = true
	}
	if l := e.minimum[axis].share; l.set && containing >= 0 {
		minimum = max(minimum, t.up(l.number*containing))
		authored = true
	}
	maximum = infinite
	if l := e.maximum[axis].pixels; l.set {
		maximum = t.pixels(l.number)
	}
	if l := e.maximum[axis].share; l.set && containing >= 0 {
		maximum = min(maximum, t.up(l.number*containing))
	}
	if !authored {
		minimum = e.found.floor[axis]
		if own >= 0 {
			minimum = min(minimum, own)
		}
		minimum = min(minimum, maximum)
	}
	return minimum, max(maximum, minimum)
}

func clamp(v, minimum, maximum float32) float32 { return max(min(v, maximum), minimum) }

// across is the size a child takes in a room it does not share with siblings
// along that axis.
func (t *Tree[I, M, D, T]) across(c *Element[I, M, D, T], axis Axis, room, containing float32, alignment Alignment) float32 {
	own := t.own(c, axis, containing)
	size := c.found.exact[axis]
	if own >= 0 {
		size = own
	}
	if (c.stretch[axis] > 0 || alignment == AlignStretch) && own < 0 {
		size = room
	}
	if c.shrink[axis] > 0 && size > room {
		size = room
	}
	minimum, maximum := t.limits(c, axis, containing, own)
	return max(clamp(size, minimum, maximum), 0)
}

// crossAlignment is what a value means across the main axis.
func crossAlignment(a Alignment) Alignment {
	switch a {
	case AlignSpaceBetween:
		return AlignStretch
	case AlignSpaceAround, AlignBaseline:
		return AlignCenter
	case AlignUnset:
		return AlignStart
	}
	return a
}

func (c *Element[I, M, D, T]) alignmentIn(parent *Element[I, M, D, T], axis Axis) Alignment {
	if c.align[axis] != AlignUnset {
		return crossAlignment(c.align[axis])
	}
	if parent == nil {
		return AlignStart
	}
	return crossAlignment(parent.childrenAlign[axis])
}

func (t *Tree[I, M, D, T]) offset(alignment Alignment, free float32) float32 {
	switch alignment {
	case AlignCenter:
		return t.down(free / 2)
	case AlignEnd:
		return free
	}
	return 0
}

// placeFreely sizes and places a root, an overlay's child or an element that
// ignores layout, on one axis, within a containing size starting at origin.
func (t *Tree[I, M, D, T]) placeFreely(c *Element[I, M, D, T], axis Axis, containing, origin float32, alignment Alignment, ignores bool) {
	start, hasStart := t.resolve(c.edge[axis][0], containing)
	end, hasEnd := t.resolve(c.edge[axis][1], containing)
	pivoted := c.pivot[axis][0].pixels.set || c.pivot[axis][0].share.set
	own := t.own(c, axis, containing)
	exact := c.found.exact[axis]
	if own >= 0 {
		exact = own
	}

	var size float32
	minimum, maximum := t.limits(c, axis, containing, own)
	switch {
	case hasStart && hasEnd && own < 0:
		size = containing - start - end
	case hasStart || hasEnd || pivoted || ignores:
		size = exact
	default:
		size = t.across(c, axis, containing, containing, alignment)
	}
	size = max(clamp(size, minimum, maximum), 0)

	pivot := func(side int) float32 {
		l := c.pivot[axis][side]
		if l.share.set {
			return t.down(l.share.number * size)
		}
		if l.pixels.set {
			return t.pixels(l.pixels.number)
		}
		return 0
	}
	var position float32
	switch {
	case hasStart:
		position = start - pivot(0)
	case hasEnd:
		position = containing - end - size + pivot(1)
	case pivoted:
		position = -pivot(0)
	default:
		if alignment == AlignStretch {
			alignment = AlignStart
		}
		position = t.offset(alignment, containing-size)
	}
	c.found.size[axis] = size
	c.found.position[axis] = origin + position
}

// item is one child of a main axis being sized.
type item[I comparable, M, D, T any] struct {
	element                *Element[I, M, D, T]
	size, minimum, maximum float32
	stretch, shrink        float32
	fraction               float32
	wraps                  bool
}

// share splits what the items are short of, or over, available.
func (t *Tree[I, M, D, T]) share(items []item[I, M, D, T], available float32) {
	var used float32
	for i := range items {
		used += items[i].size
	}
	switch {
	case available > used:
		t.grow(items, available-used)
	case available < used:
		t.shrinkItems(items, used-available)
	}
}

func (t *Tree[I, M, D, T]) grow(items []item[I, M, D, T], remaining float32) {
	for range items {
		var total float32
		for i := range items {
			if items[i].stretch > 0 && items[i].size < items[i].maximum {
				total += items[i].stretch
			}
		}
		if total == 0 || remaining <= 0.001 {
			return
		}
		var consumed float32
		for i := range items {
			it := &items[i]
			if it.stretch <= 0 || it.size >= it.maximum {
				continue
			}
			before := it.size
			it.size = min(it.size+remaining*it.stretch/total, it.maximum)
			consumed += it.size - before
		}
		remaining -= consumed
	}
}

func (t *Tree[I, M, D, T]) shrinkItems(items []item[I, M, D, T], remaining float32) {
	for range 2 * len(items) {
		if remaining <= 0.001 {
			return
		}
		var largest, next float32
		if t.Shortfall == ShortfallLargestFirst {
			for i := range items {
				if shrinkable(&items[i]) {
					largest = max(largest, items[i].size)
				}
			}
			for i := range items {
				if shrinkable(&items[i]) && items[i].size < largest-0.01 {
					next = max(next, items[i].size)
				}
			}
		}
		wrappingOnly := false
		if t.Shortfall == ShortfallWrappingFirst {
			for i := range items {
				wrappingOnly = wrappingOnly || (items[i].wraps && shrinkable(&items[i]))
			}
		}
		var total float32
		for i := range items {
			if weight := t.shortfallWeight(&items[i], largest, wrappingOnly); weight > 0 {
				total += weight
			}
		}
		if total == 0 {
			return
		}
		take := remaining
		if t.Shortfall == ShortfallLargestFirst {
			var heaviest float32
			for i := range items {
				heaviest = max(heaviest, t.shortfallWeight(&items[i], largest, wrappingOnly))
			}
			take = min(remaining, (largest-next)*total/heaviest)
		}
		var consumed float32
		for i := range items {
			it := &items[i]
			weight := t.shortfallWeight(it, largest, wrappingOnly)
			if weight <= 0 {
				continue
			}
			before := it.size
			it.size = max(it.size-take*weight/total, it.minimum)
			consumed += before - it.size
		}
		if consumed <= 0.001 {
			return
		}
		remaining -= consumed
	}
}

func shrinkable[I comparable, M, D, T any](it *item[I, M, D, T]) bool {
	return it.shrink > 0 && it.size > it.minimum+0.001
}

func (t *Tree[I, M, D, T]) shortfallWeight(it *item[I, M, D, T], largest float32, wrappingOnly bool) float32 {
	if !shrinkable(it) || (wrappingOnly && !it.wraps) {
		return 0
	}
	switch t.Shortfall {
	case ShortfallByRoom:
		return it.shrink * (it.size - it.minimum)
	case ShortfallLargestFirst:
		if it.size < largest-0.01 {
			return 0
		}
	}
	return it.shrink
}

// round makes the items whole pixels that add up to what they added up to:
// each is rounded down, and the pixels left over go to those that lost the
// most, the earlier first. Three thirds of 100 are 34, 33, 33.
func (t *Tree[I, M, D, T]) round(items []item[I, M, D, T]) {
	if t.FloatingPointPosition {
		return
	}
	var total, floors float32
	for i := range items {
		total += items[i].size
		whole := t.down(items[i].size)
		items[i].fraction = items[i].size - whole
		items[i].size = whole
		floors += whole
	}
	for left := int(t.up(total) - floors); left > 0; left-- {
		most := 0
		for i := range items {
			if items[i].fraction > items[most].fraction+0.001 {
				most = i
			}
		}
		items[most].size++
		items[most].fraction = -1
	}
}

// along places the items along their axis in a room of available, from origin.
func (t *Tree[I, M, D, T]) along(items []item[I, M, D, T], axis Axis, available, gap, origin float32, alignment Alignment) {
	var used float32
	for i := range items {
		used += items[i].size
	}
	count := len(items)
	used += gap * float32(max(count-1, 0))
	free := max(available-used, 0)
	var lead, extra float32
	switch alignment {
	case AlignCenter, AlignBaseline:
		lead = free / 2
	case AlignEnd:
		lead = free
	case AlignSpaceBetween:
		if count > 1 {
			extra = free / float32(count-1)
		}
	case AlignSpaceAround:
		if count > 0 {
			extra = free / float32(count)
			lead = extra / 2
		}
	}
	at := lead
	for i := range items {
		items[i].element.found.size[axis] = items[i].size
		items[i].element.found.position[axis] = origin + t.down(at)
		at += items[i].size + gap + extra
	}
}

// flowItem is a child of a horizontal or vertical element on its main axis.
func (t *Tree[I, M, D, T]) flowItem(parent, c *Element[I, M, D, T], axis Axis, content float32) item[I, M, D, T] {
	own := t.own(c, axis, content)
	basis := c.found.exact[axis]
	if l := c.size[axis].share; l.set {
		basis = l.of(content)
	} else if own >= 0 {
		basis = own
	}
	minimum, maximum := t.limits(c, axis, content, own)
	stretch := c.stretch[axis]
	if stretch == 0 && parent.childrenAlign[axis] == AlignStretch && !c.sized(axis) {
		stretch = 1
	}
	return item[I, M, D, T]{element: c, size: max(clamp(basis, minimum, maximum), 0),
		minimum: minimum, maximum: maximum, stretch: stretch, shrink: c.shrink[axis], wraps: axis == X && c.found.wraps}
}

// of is a share of a containing size, unrounded: a line rounds its shares
// together.
func (v value) of(containing float32) float32 { return max(v.number*containing, 0) }

func inFlow[I comparable, M, D, T any](c *Element[I, M, D, T]) bool {
	return c.flags&flagIgnoreLayout == 0 && !c.found.hidden
}
