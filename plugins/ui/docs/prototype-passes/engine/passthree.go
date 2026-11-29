package engine

import "github.com/dvoyni/cog/libs/m"

// Pass 3. Going down it gives each child its final height, then its place and
// its clip.

func (t *Tree[I, M, D, T]) layoutHeights(e *Element[I, M, D, T], screen m.Rect) {
	if e.first == nil {
		return
	}
	height := e.found.size[Y]
	top, bottom := t.paddingSides(e, Y, height)
	content := max(height-top-bottom, 0)
	switch e.layout {
	case LayoutHorizontal:
		t.rowHeights(e, top, content)
	case LayoutVertical:
		t.columnHeights(e, top, content)
	case LayoutGrid:
		t.gridHeights(e, top, content)
	}
	for c := e.first; c != nil; c = c.next {
		switch {
		case c.flags&flagIgnoreLayout != 0:
			t.placeFreely(c, Y, height, 0, c.alignmentIn(e, Y), true)
		case e.layout == LayoutOverlay:
			t.placeFreely(c, Y, content, top, c.alignmentIn(e, Y), false)
		}
	}
	for c := e.first; c != nil; c = c.next {
		if c.found.hidden {
			continue
		}
		c.found.position[X] += e.found.position[X]
		c.found.position[Y] += e.found.position[Y]
		clip := e.found.children
		if c.flags&flagIgnoreClip != 0 {
			clip = screen
		}
		t.settle(c, clip, screen)
		t.layoutHeights(c, screen)
	}
}

// settle keeps an element on the screen if it asks to be, and finds its clip
// and its children's.
func (t *Tree[I, M, D, T]) settle(e *Element[I, M, D, T], clip, screen m.Rect) {
	if e.flags&flagStayOnScreen != 0 {
		e.found.position[X] = max(min(e.found.position[X], screen.Width-e.found.size[X]), 0)
		e.found.position[Y] = max(min(e.found.position[Y], screen.Height-e.found.size[Y]), 0)
	}
	e.found.clip = clip
	left := max(clip.X, e.found.position[X])
	top := max(clip.Y, e.found.position[Y])
	e.found.children = m.Rect{
		X: left, Y: top,
		Width:  max(min(clip.X+clip.Width, e.found.position[X]+e.found.size[X])-left, 0),
		Height: max(min(clip.Y+clip.Height, e.found.position[Y]+e.found.size[Y])-top, 0),
	}
}

func (t *Tree[I, M, D, T]) rowHeights(e *Element[I, M, D, T], top, content float32) {
	gap := t.gapOf(e, Y, content)
	y := top
	for c := t.firstInFlow(e.first); c != nil; {
		line := c.found.line
		height, above := t.lineHeight(e, c)
		if e.flags&flagWrap == 0 {
			height = content
		}
		for ; c != nil && (e.flags&flagWrap == 0 || c.found.line == line); c = t.firstInFlow(c.next) {
			if onBaseline(e, c) {
				c.found.size[Y] = t.across(c, Y, height, content, AlignStart)
				c.found.position[Y] = y + above - c.found.baseline
				continue
			}
			alignment := c.alignmentIn(e, Y)
			size := t.across(c, Y, height, content, alignment)
			c.found.size[Y] = size
			c.found.position[Y] = y + t.offset(alignment, height-size)
		}
		y += height + gap
	}
}

func (t *Tree[I, M, D, T]) columnHeights(e *Element[I, M, D, T], top, content float32) {
	gap := t.gapOf(e, Y, content)
	wraps := e.flags&flagWrap != 0 && e.found.fixed[Y] >= 0
	t.items = t.items[:0]
	line := 0
	flush := func() {
		if len(t.items) == 0 {
			return
		}
		t.share(t.items, content-gap*float32(len(t.items)-1))
		t.round(t.items)
		t.along(t.items, Y, content, gap, top, e.childrenAlign[Y])
		t.items = t.items[:0]
	}
	for c := t.firstInFlow(e.first); c != nil; c = t.firstInFlow(c.next) {
		if wraps && c.found.line != line {
			flush()
			line = c.found.line
		}
		t.items = append(t.items, t.flowItem(e, c, Y, content))
	}
	flush()
}
