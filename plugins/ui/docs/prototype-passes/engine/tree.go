package engine

import "github.com/dvoyni/cog/libs/m"

const chunkLength = 256

// ShortfallRule is how a horizontal or vertical element splits what its
// children are too big by. ShortfallLargestFirst is the decided one; the
// others are what it was chosen over.
type ShortfallRule uint8

const (
	// ShortfallLargestFirst takes it from the largest until it matches the
	// next, and so on, weights splitting what is taken from equals.
	ShortfallLargestFirst ShortfallRule = iota
	// ShortfallByWeight splits it by ShrinkX/Y weights alone.
	ShortfallByWeight
	// ShortfallByRoom splits it by weight times room above the minimum.
	ShortfallByRoom
	// ShortfallWrappingFirst takes it by weight from what can wrap, and from
	// the rest only once that is at its minimum.
	ShortfallWrappingFirst
)

// Tree holds the elements, the roots and the scratch the passes reuse.
type Tree[I comparable, M, D, T any] struct {
	Measure               M
	Scale                 float32
	FloatingPointPosition bool
	Shortfall             ShortfallRule

	chunks []*[chunkLength]Element[I, M, D, T]
	used   int
	roots  []*Element[I, M, D, T]

	screen [2]float32
	items  []item[I, M, D, T]
	tracks []track
}

// Reset takes every element back.
func (t *Tree[I, M, D, T]) Reset() {
	t.used = 0
	t.roots = t.roots[:0]
}

// New takes the next element.
func (t *Tree[I, M, D, T]) New() *Element[I, M, D, T] {
	chunk, at := t.used/chunkLength, t.used%chunkLength
	if chunk == len(t.chunks) {
		t.chunks = append(t.chunks, new([chunkLength]Element[I, M, D, T]))
	}
	t.used++
	e := &t.chunks[chunk][at]
	*e = Element[I, M, D, T]{shrink: [2]float32{1, 1}}
	return e
}

// Count is how many elements the tree holds.
func (t *Tree[I, M, D, T]) Count() int { return t.used }

func (t *Tree[I, M, D, T]) Add(root *Element[I, M, D, T]) { t.roots = append(t.roots, root) }

func (t *Tree[I, M, D, T]) Roots() []*Element[I, M, D, T] { return t.roots }

func (t *Tree[I, M, D, T]) Overlay(children ...*Element[I, M, D, T]) *Element[I, M, D, T] {
	return t.container(LayoutOverlay, children)
}
func (t *Tree[I, M, D, T]) Horizontal(children ...*Element[I, M, D, T]) *Element[I, M, D, T] {
	return t.container(LayoutHorizontal, children)
}
func (t *Tree[I, M, D, T]) Vertical(children ...*Element[I, M, D, T]) *Element[I, M, D, T] {
	return t.container(LayoutVertical, children)
}
func (t *Tree[I, M, D, T]) Grid(children ...*Element[I, M, D, T]) *Element[I, M, D, T] {
	return t.container(LayoutGrid, children)
}
func (t *Tree[I, M, D, T]) Spacer() *Element[I, M, D, T] {
	return t.New().StretchX(1).StretchY(1)
}

// Layout finds every size and place in three passes, each one walk of the
// tree, entering an element before its children and leaving it after them.
func (t *Tree[I, M, D, T]) Layout(screen m.Vec2) {
	if t.Scale == 0 {
		t.Scale = 1
	}
	t.screen = [2]float32{t.pixels(screen.X), t.pixels(screen.Y)}
	bounds := m.Rect{Width: t.screen[X], Height: t.screen[Y]}

	// Pass 1. Down: what is known of a size before any width. Up: exact and
	// minimum widths, and heights with nothing wrapped.
	for _, root := range t.roots {
		t.know(root, t.screen, t.screen, LayoutOverlay, nil)
		t.measureWidths(root, t.screen)
	}
	// Pass 2. Down: final widths. Up: exact and minimum heights.
	for _, root := range t.roots {
		t.placeFreely(root, X, t.screen[X], 0, AlignStart, false)
		t.layoutWidths(root)
	}
	// Pass 3. Down: final heights, places and clips.
	for _, root := range t.roots {
		t.placeFreely(root, Y, t.screen[Y], 0, AlignStart, false)
		t.settle(root, bounds, bounds)
		t.layoutHeights(root, bounds)
	}
}

// Rect is where e was laid out, in logical units.
func (t *Tree[I, M, D, T]) Rect(e *Element[I, M, D, T]) m.Rect {
	return m.Rect{
		X: e.found.position[X] / t.Scale, Y: e.found.position[Y] / t.Scale,
		Width: e.found.size[X] / t.Scale, Height: e.found.size[Y] / t.Scale,
	}
}

// Content is e's content box, in logical units.
func (t *Tree[I, M, D, T]) Content(e *Element[I, M, D, T]) m.Rect {
	left, right := t.paddingSides(e, X, e.found.size[X])
	top, bottom := t.paddingSides(e, Y, e.found.size[Y])
	return m.Rect{
		X: (e.found.position[X] + left) / t.Scale, Y: (e.found.position[Y] + top) / t.Scale,
		Width:  max(e.found.size[X]-left-right, 0) / t.Scale,
		Height: max(e.found.size[Y]-top-bottom, 0) / t.Scale,
	}
}

// Sizes is what the passes found of e before it was given its final size.
func (t *Tree[I, M, D, T]) Sizes(e *Element[I, M, D, T]) (exact, minimum m.Vec2) {
	return m.Vec2{X: e.found.exact[X] / t.Scale, Y: e.found.exact[Y] / t.Scale},
		m.Vec2{X: e.found.floor[X] / t.Scale, Y: e.found.floor[Y] / t.Scale}
}

// Clip is the rectangle e is cut to, in logical units.
func (t *Tree[I, M, D, T]) Clip(e *Element[I, M, D, T]) m.Rect {
	c := e.found.clip
	return m.Rect{X: c.X / t.Scale, Y: c.Y / t.Scale, Width: c.Width / t.Scale, Height: c.Height / t.Scale}
}

func (t *Tree[I, M, D, T]) container(layout Layout, children []*Element[I, M, D, T]) *Element[I, M, D, T] {
	e := t.New()
	e.layout = layout
	return e.Children(children...)
}
