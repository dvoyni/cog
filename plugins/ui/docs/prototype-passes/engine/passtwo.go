package engine

// Pass 2. Going down it gives each child its final width, breaking wrapping
// lines and settling grid columns; coming up it finds exact and minimum
// heights, asking a visual for its height at the width it has.

func (t *Tree[I, M, D, T]) layoutWidths(e *Element[I, M, D, T]) {
	width := e.found.size[X]
	if e.first != nil {
		left, right := t.paddingSides(e, X, width)
		content := max(width-left-right, 0)
		switch e.layout {
		case LayoutHorizontal:
			t.rowWidths(e, left, content)
		case LayoutVertical:
			t.columnWidths(e, left, content)
		case LayoutGrid:
			t.gridWidths(e, left, content)
		}
		for c := e.first; c != nil; c = c.next {
			switch {
			case c.flags&flagIgnoreLayout != 0:
				t.placeFreely(c, X, width, 0, c.alignmentIn(e, X), true)
			case e.layout == LayoutOverlay:
				t.placeFreely(c, X, content, left, c.alignmentIn(e, X), false)
			}
		}
		for c := e.first; c != nil; c = c.next {
			if !c.found.hidden {
				t.layoutWidths(c)
			}
		}
	}
	t.measureHeights(e)
}

func (t *Tree[I, M, D, T]) rowWidths(e *Element[I, M, D, T], left, content float32) {
	gap := t.gapOf(e, X, content)
	t.items = t.items[:0]
	for c := e.first; c != nil; c = c.next {
		if inFlow(c) {
			t.items = append(t.items, t.flowItem(e, c, X, content))
		}
	}
	wraps := e.flags&flagWrap != 0
	start, line := 0, 0
	var used float32
	for i := 0; i <= len(t.items); i++ {
		breaks := i == len(t.items) || (wraps && i > start && used+gap+t.items[i].size > content+0.001)
		if breaks && i > start {
			run := t.items[start:i]
			t.share(run, content-gap*float32(len(run)-1))
			t.round(run)
			t.along(run, X, content, gap, left, e.childrenAlign[X])
			for k := range run {
				run[k].element.found.line = line
			}
			start, used, line = i, 0, line+1
		}
		if i < len(t.items) {
			if i > start {
				used += gap
			}
			used += t.items[i].size
		}
	}
}

func (t *Tree[I, M, D, T]) columnWidths(e *Element[I, M, D, T], left, content float32) {
	if e.flags&flagWrap != 0 && e.found.fixed[Y] >= 0 {
		t.wrappedColumnPlaces(e, left, content)
		return
	}
	for c := e.first; c != nil; c = c.next {
		if !inFlow(c) {
			continue
		}
		alignment := c.alignmentIn(e, X)
		size := t.across(c, X, content, content, alignment)
		c.found.size[X] = size
		c.found.position[X] = left + t.offset(alignment, content-size)
	}
}

func (t *Tree[I, M, D, T]) wrappedColumnPlaces(e *Element[I, M, D, T], left, content float32) {
	gap := t.gapOf(e, X, content)
	t.tracks = t.tracks[:0]
	for c := e.first; c != nil; c = c.next {
		if !inFlow(c) {
			continue
		}
		for len(t.tracks) <= c.found.line {
			t.tracks = append(t.tracks, track{})
		}
		minimum, _ := t.limits(c, X, content, c.found.fixed[X])
		column := &t.tracks[c.found.line]
		column.size = max(column.size, c.found.exact[X])
		column.floor = max(column.floor, minimum)
	}
	t.fitTracks(content-gap*float32(max(len(t.tracks)-1, 0)), false)
	t.placeTracks(gap)
	for c := e.first; c != nil; c = c.next {
		if !inFlow(c) {
			continue
		}
		column := t.tracks[c.found.line]
		alignment := c.alignmentIn(e, X)
		size := t.across(c, X, column.size, content, alignment)
		c.found.size[X] = size
		c.found.position[X] = left + column.offset + t.offset(alignment, column.size-size)
	}
}

func (t *Tree[I, M, D, T]) measureHeights(e *Element[I, M, D, T]) {
	width := e.found.size[X]
	content := max(width-t.padding(e, X, width), 0)
	height, floor := e.found.visualSize[Y], e.found.visualMinimum[Y]
	if e.wrapped != nil && e.flags&flagIgnoreVisual == 0 {
		height = t.pixels(e.wrapped.HeightForWidth(t.Measure, content/t.Scale))
		floor = height
	}
	var childrenHeight, childrenFloor float32
	if e.flags&flagIgnoreChildren == 0 && e.first != nil {
		childrenHeight, childrenFloor = t.childrenHeights(e)
	}

	pad := t.padding(e, Y, unknown)
	exact := max(height, childrenHeight) + pad
	e.found.floor[Y] = max(floor, childrenFloor) + pad
	if e.found.fixed[Y] >= 0 {
		exact = e.found.fixed[Y]
	} else if r, _ := t.ratio(e); r > 0 && !e.sized(Y) {
		exact = e.found.known[Y]
		if exact < 0 {
			exact = t.heightFor(e, width)
		}
	}
	minimum, maximum := t.limits(e, Y, e.found.containing[Y], e.found.fixed[Y])
	e.found.exact[Y] = clamp(exact, minimum, maximum)
	if e.found.aligned {
		e.found.baseline, e.found.hasBaseline = t.baselineOf(e, content, e.found.exact[Y])
	}
}

// childrenHeights is the height e's children give it and the least they let it
// be, their widths being final.
func (t *Tree[I, M, D, T]) childrenHeights(e *Element[I, M, D, T]) (height, floor float32) {
	inner := float32(unknown)
	if e.found.fixed[Y] >= 0 {
		inner = max(e.found.fixed[Y]-t.padding(e, Y, unknown), 0)
	}
	gap := t.gapOf(e, Y, inner)
	switch e.layout {
	case LayoutHorizontal:
		lines := 0
		for c := t.firstInFlow(e.first); c != nil; {
			line := c.found.line
			lineHeight, _ := t.lineHeight(e, c)
			var lineFloor float32
			for ; c != nil && c.found.line == line; c = t.firstInFlow(c.next) {
				minimum, _ := t.limits(c, Y, inner, c.found.fixed[Y])
				lineFloor = max(lineFloor, minimum)
				if e.flags&flagWrap == 0 {
					line = c.found.line
				}
			}
			height += lineHeight
			floor += lineFloor
			lines++
		}
		height += gap * float32(max(lines-1, 0))
		floor += gap * float32(max(lines-1, 0))

	case LayoutVertical:
		wraps := e.flags&flagWrap != 0 && e.found.fixed[Y] >= 0
		var run, runFloor float32
		line, count := 0, 0
		for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
			if wraps && c.found.line != line {
				line, run, runFloor, count = c.found.line, 0, 0, 0
			}
			if count > 0 {
				run += gap
				runFloor += gap
			}
			minimum, _ := t.limits(c, Y, inner, c.found.fixed[Y])
			run += c.found.exact[Y]
			runFloor += minimum
			count++
			height = max(height, run)
			floor = max(floor, runFloor)
		}

	case LayoutOverlay:
		for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
			minimum, _ := t.limits(c, Y, inner, c.found.fixed[Y])
			height = max(height, t.contribution(c, Y, c.found.exact[Y]))
			floor = max(floor, t.contribution(c, Y, minimum))
		}

	case LayoutGrid:
		t.rowTracks(e, inner)
		gaps := gap * float32(max(len(t.tracks)-1, 0))
		for i := range t.tracks {
			height += t.tracks[i].size
			floor += t.tracks[i].floor
		}
		height += gaps
		floor += gaps
	}
	return height, floor
}

// lineHeight is how tall the line starting at first is, and how far below its
// top the baselines aligned on it sit. A row that does not wrap is one line.
func (t *Tree[I, M, D, T]) lineHeight(e, first *Element[I, M, D, T]) (height, above float32) {
	var below float32
	line := first.found.line
	for c := first; c != nil; c = t.firstInFlow(c.next) {
		if e.flags&flagWrap != 0 && c.found.line != line {
			break
		}
		height = max(height, c.found.exact[Y])
		if onBaseline(e, c) {
			above = max(above, c.found.baseline)
			below = max(below, c.found.exact[Y]-c.found.baseline)
		}
	}
	return max(height, above+below), above
}

func onBaseline[I comparable, M, D, T any](parent, c *Element[I, M, D, T]) bool {
	alignment := c.align[Y]
	if alignment == AlignUnset {
		alignment = parent.childrenAlign[Y]
	}
	return parent.layout == LayoutHorizontal && alignment == AlignBaseline && c.found.hasBaseline
}

// baselineOf is where e's first baseline sits below its top: its visual's, else
// a row's shared one or a row's or column's first child's.
func (t *Tree[I, M, D, T]) baselineOf(e *Element[I, M, D, T], content, height float32) (float32, bool) {
	if e.based == nil && e.first == nil {
		return 0, false
	}
	top, bottom := t.paddingSides(e, Y, unknown)
	if e.based != nil {
		inner := max(height-top-bottom, 0)
		if baseline, ok := e.based.Baseline(t.Measure, content/t.Scale, inner/t.Scale); ok {
			return top + t.pixels(baseline), true
		}
	}
	if e.layout != LayoutHorizontal && e.layout != LayoutVertical {
		return 0, false
	}
	first := t.firstInFlow(e.first)
	if first == nil {
		return 0, false
	}
	if e.layout == LayoutHorizontal {
		if _, above := t.lineHeight(e, first); above > 0 {
			return top + above, true
		}
	}
	if !first.found.hasBaseline {
		return 0, false
	}
	var offset float32
	if e.layout == LayoutHorizontal {
		offset = t.offset(first.alignmentIn(e, Y), max(height-top-bottom-first.found.exact[Y], 0))
	}
	return top + offset + first.found.baseline, true
}

func (t *Tree[I, M, D, T]) firstInFlow(c *Element[I, M, D, T]) *Element[I, M, D, T] {
	for c != nil && !inFlow(c) {
		c = c.next
	}
	return c
}
