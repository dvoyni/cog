package engine

// Pass 1. Going down it records what is known of each size before any width is
// found; coming up it finds exact and minimum widths, and the heights things
// would have with nothing wrapped.

// know records what is known of c's sizes, given its parent's fixed and known
// content sizes (its whole box for an element that ignores layout).
func (t *Tree[I, M, D, T]) know(c *Element[I, M, D, T], fixedIn, knownIn [2]float32, layout Layout, parent *Element[I, M, D, T]) {
	c.found = found{}
	ignores := c.flags&flagIgnoreLayout != 0
	free := parent == nil || ignores || layout == LayoutOverlay
	c.found.containing = fixedIn
	if parent != nil && parent.layout == LayoutHorizontal {
		alignment := c.align[Y]
		if alignment == AlignUnset {
			alignment = parent.childrenAlign[Y]
		}
		c.found.aligned = alignment == AlignBaseline
	}
	if parent != nil && parent.found.aligned {
		c.found.aligned = true
	}
	for axis := X; axis <= Y; axis++ {
		fixed := float32(unknown)
		if v, ok := t.resolve(c.size[axis], fixedIn[axis]); ok {
			fixed = v
		}
		known := fixed
		switch {
		case c.size[axis].share.set && knownIn[axis] >= 0:
			known = t.up(c.size[axis].share.number * knownIn[axis])
		case !c.sized(axis) && knownIn[axis] >= 0:
			cross := free || (layout == LayoutHorizontal && axis == Y) || (layout == LayoutVertical && axis == X)
			start, hasStart := t.resolve(c.edge[axis][0], knownIn[axis])
			end, hasEnd := t.resolve(c.edge[axis][1], knownIn[axis])
			switch {
			case free && hasStart && hasEnd:
				known = max(knownIn[axis]-start-end, 0)
			case free && (hasStart || hasEnd):
			case cross && !ignores && (c.stretch[axis] > 0 || c.alignmentIn(parent, axis) == AlignStretch):
				known = knownIn[axis]
			}
		}
		if known > knownIn[axis] && knownIn[axis] >= 0 && !free && c.shrink[axis] > 0 &&
			((layout == LayoutHorizontal && axis == Y) || (layout == LayoutVertical && axis == X)) {
			known = knownIn[axis]
		}
		// The content's minimum is not found yet, and an author's size beats
		// it, so only the author's limits hold.
		minimum, maximum := t.limits(c, axis, fixedIn[axis], 0)
		if known >= 0 {
			known = clamp(known, minimum, maximum)
		}
		if fixed >= 0 {
			fixed = clamp(fixed, minimum, maximum)
		}
		c.found.fixed[axis] = fixed
		c.found.known[axis] = known
	}
}

func (t *Tree[I, M, D, T]) measureWidths(e *Element[I, M, D, T], containing [2]float32) {
	var fixed, known [2]float32
	for axis := X; axis <= Y; axis++ {
		pad := t.padding(e, axis, unknown)
		fixed[axis], known[axis] = unknown, unknown
		if e.found.fixed[axis] >= 0 {
			fixed[axis] = max(e.found.fixed[axis]-pad, 0)
		}
		if e.found.known[axis] >= 0 {
			known[axis] = max(e.found.known[axis]-pad, 0)
		}
	}
	childFixed, childKnown := fixed, known
	wraps := e.flags&flagWrap != 0
	switch {
	case e.layout == LayoutGrid:
		childFixed, childKnown = [2]float32{unknown, unknown}, [2]float32{unknown, unknown}
	case wraps && e.layout == LayoutHorizontal:
		childFixed[Y], childKnown[Y] = unknown, unknown
	case wraps && e.layout == LayoutVertical:
		childFixed[X], childKnown[X] = unknown, unknown
	}

	capacity := -1
	if e.layout == LayoutGrid && e.columns > 0 && e.rows > 0 {
		capacity = e.columns * e.rows
	}
	count := 0
	for c := e.first; c != nil; c = c.next {
		if c.flags&flagIgnoreLayout != 0 {
			t.know(c, e.found.fixed, e.found.known, e.layout, e)
			t.measureWidths(c, e.found.fixed)
			continue
		}
		count++
		if capacity >= 0 && count > capacity {
			c.found.hidden = true
			continue
		}
		t.know(c, childFixed, childKnown, e.layout, e)
		t.measureWidths(c, childFixed)
	}

	if e.visual != nil && e.flags&flagIgnoreVisual == 0 {
		size := e.visual.DefaultSize(t.Measure)
		e.found.visualSize = [2]float32{t.pixels(size.X), t.pixels(size.Y)}
		if e.smallest != nil {
			smallest := e.smallest.MinimumSize(t.Measure)
			e.found.visualMinimum = [2]float32{t.pixels(smallest.X), t.pixels(smallest.Y)}
		}
	}

	var width, floor, unwrapped float32
	if e.flags&flagIgnoreChildren == 0 && e.first != nil {
		width, floor, unwrapped = t.childrenWidths(e, fixed)
	}

	e.found.wraps = (e.wrapped != nil && e.found.visualMinimum[X] < e.found.visualSize[X]) ||
		(e.layout == LayoutHorizontal && e.flags&flagWrap != 0) ||
		(e.layout == LayoutGrid && e.columns == 0 && e.rows == 0 && e.first != nil)
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		e.found.wraps = e.found.wraps || c.found.wraps
	}

	pad := t.padding(e, X, unknown)
	e.found.floor[X] = max(e.found.visualMinimum[X], floor) + pad
	exact := max(e.found.visualSize[X], width) + pad
	if e.found.fixed[X] >= 0 {
		exact = e.found.fixed[X]
	} else if r, _ := t.ratio(e); r > 0 && e.found.known[X] < 0 && e.found.known[Y] >= 0 {
		exact = t.widthFor(e, e.found.known[Y])
	}
	minimum, maximum := t.limits(e, X, containing[X], e.found.fixed[X])
	e.found.exact[X] = clamp(exact, minimum, maximum)

	height := max(e.found.visualSize[Y], unwrapped) + t.padding(e, Y, unknown)
	if e.found.fixed[Y] >= 0 {
		height = e.found.fixed[Y]
	} else if r, _ := t.ratio(e); r > 0 {
		height = e.found.known[Y]
		if height < 0 {
			height = t.heightFor(e, e.found.exact[X])
		}
	}
	minimum, maximum = t.limits(e, Y, containing[Y], 0)
	e.found.unwrapped = clamp(height, minimum, maximum)
}

// childrenWidths is the width e's children give it, the least they let it be,
// and the height they would have unwrapped.
func (t *Tree[I, M, D, T]) childrenWidths(e *Element[I, M, D, T], fixed [2]float32) (width, floor, unwrapped float32) {
	switch e.layout {
	case LayoutHorizontal:
		gap := t.gapOf(e, X, fixed[X])
		count := 0
		var widestFloor float32
		for c := e.first; c != nil; c = c.next {
			if !inFlow(c) {
				continue
			}
			minimum, _ := t.limits(c, X, fixed[X], c.found.fixed[X])
			width += c.found.exact[X]
			floor += minimum
			widestFloor = max(widestFloor, minimum)
			unwrapped = max(unwrapped, c.found.unwrapped)
			count++
		}
		width += gap * float32(max(count-1, 0))
		floor += gap * float32(max(count-1, 0))
		if e.flags&flagWrap != 0 {
			floor = widestFloor
		}

	case LayoutVertical:
		if e.flags&flagWrap != 0 && e.found.fixed[Y] >= 0 {
			return t.wrappedColumnWidths(e, fixed)
		}
		gap := t.gapOf(e, Y, fixed[Y])
		count := 0
		for c := e.first; c != nil; c = c.next {
			if !inFlow(c) {
				continue
			}
			minimum, _ := t.limits(c, X, fixed[X], c.found.fixed[X])
			width = max(width, c.found.exact[X])
			floor = max(floor, minimum)
			unwrapped += c.found.unwrapped
			count++
		}
		unwrapped += gap * float32(max(count-1, 0))

	case LayoutOverlay:
		for c := e.first; c != nil; c = c.next {
			if !inFlow(c) {
				continue
			}
			minimum, _ := t.limits(c, X, fixed[X], c.found.fixed[X])
			width = max(width, t.contribution(c, X, c.found.exact[X]))
			floor = max(floor, t.contribution(c, X, minimum))
			unwrapped = max(unwrapped, t.contribution(c, Y, c.found.unwrapped))
		}

	case LayoutGrid:
		return t.gridContent(e, fixed)
	}
	return width, floor, unwrapped
}

// spans is whether two opposite relative edges give c its size on an axis,
// so that it gives its parent none but an author's minimum, as in v1.
func spans[I comparable, M, D, T any](c *Element[I, M, D, T], axis Axis) bool {
	return c.edge[axis][0].share.set && c.edge[axis][1].share.set && !c.sized(axis)
}

// contribution is what a child of an overlay adds along an axis to its parent:
// its pixel edges around size, or nothing but its minimum where it spans.
func (t *Tree[I, M, D, T]) contribution(c *Element[I, M, D, T], axis Axis, size float32) float32 {
	if spans(c, axis) {
		minimum, _ := t.limits(c, axis, unknown, 0)
		return minimum
	}
	start, _ := t.resolve(c.edge[axis][0], unknown)
	end, _ := t.resolve(c.edge[axis][1], unknown)
	return start + size + end
}

// wrappedColumnWidths breaks a wrapping vertical element's children into
// columns by their unwrapped heights, its height being set in pixels.
func (t *Tree[I, M, D, T]) wrappedColumnWidths(e *Element[I, M, D, T], fixed [2]float32) (width, floor, unwrapped float32) {
	gapX, gapY := t.gapOf(e, X, fixed[X]), t.gapOf(e, Y, fixed[Y])
	line := 0
	var used, columnWidth, columnFloor float32
	first := true
	for c := e.first; c != nil; c = c.next {
		if !inFlow(c) {
			continue
		}
		if !first && used+gapY+c.found.unwrapped > fixed[Y] {
			width += columnWidth + gapX
			floor += columnFloor + gapX
			line++
			used, columnWidth, columnFloor, first = 0, 0, 0, true
		}
		if !first {
			used += gapY
		}
		used += c.found.unwrapped
		minimum, _ := t.limits(c, X, unknown, c.found.fixed[X])
		columnWidth = max(columnWidth, c.found.exact[X])
		columnFloor = max(columnFloor, minimum)
		c.found.line = line
		first = false
	}
	return width + columnWidth, floor + columnFloor, fixed[Y]
}

// ratio is width over height, and whether it is kept inside the padding, as a
// visual's is, or of the whole box, as an author's is.
func (t *Tree[I, M, D, T]) ratio(e *Element[I, M, D, T]) (float32, bool) {
	if e.ratio > 0 {
		return e.ratio, false
	}
	if e.flags&flagPreserveRatio != 0 && e.found.visualSize[X] > 0 && e.found.visualSize[Y] > 0 {
		return e.found.visualSize[X] / e.found.visualSize[Y], true
	}
	return 0, false
}

func (t *Tree[I, M, D, T]) widthFor(e *Element[I, M, D, T], height float32) float32 {
	r, inside := t.ratio(e)
	if !inside {
		return t.up(height * r)
	}
	return t.up(max(height-t.padding(e, Y, unknown), 0)*r) + t.padding(e, X, unknown)
}

func (t *Tree[I, M, D, T]) heightFor(e *Element[I, M, D, T], width float32) float32 {
	r, inside := t.ratio(e)
	if !inside {
		return t.up(width / r)
	}
	return t.up(max(width-t.padding(e, X, unknown), 0)/r) + t.padding(e, Y, unknown)
}
