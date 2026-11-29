// Package engine is a throwaway layout engine in libs/ui's shape: it imports
// libs/m alone, and is generic over the game's ID, the objects visuals measure
// and draw with, and the material. PROTOTYPE (cog#981): throwaway.
package engine

import "github.com/dvoyni/cog/libs/m"

// Visual gives an element its look and the size that look asks for, in
// logical units, of the content box.
type Visual[M, D any] interface {
	DefaultSize(measure M) m.Vec2
	Draw(draw D, content m.Rect)
}

// MinimumSizeVisual has a size it cannot go below, zero if it does not say.
type MinimumSizeVisual[M any] interface {
	MinimumSize(measure M) m.Vec2
}

// HeightForWidthVisual has a height that depends on the width it is given.
type HeightForWidthVisual[M any] interface {
	HeightForWidth(measure M, width float32) float32
}

// BaselineVisual has a line to be aligned on, told its content box's size.
type BaselineVisual[M any] interface {
	Baseline(measure M, width, height float32) (float32, bool)
}

type Axis int

const (
	X Axis = iota
	Y
)

type Alignment uint8

const (
	AlignUnset Alignment = iota
	AlignStart
	AlignCenter
	AlignEnd
	AlignStretch
	AlignSpaceBetween
	AlignSpaceAround
	AlignBaseline
)

type Layout uint8

const (
	LayoutOverlay Layout = iota
	LayoutHorizontal
	LayoutVertical
	LayoutGrid
)

type value struct {
	number float32
	set    bool
}

func given(number float32) value { return value{number: number, set: true} }

// length keeps an exact value, in logical units, and a relative one, a share,
// apart.
type length struct {
	pixels value
	share  value
}

type flags uint16

const (
	flagIgnoreLayout flags = 1 << iota
	flagIgnoreClip
	flagStayOnScreen
	flagWrap
	flagPreserveRatio
	flagIgnoreVisual
	flagIgnoreChildren
)

// Element is one part of a tree: preallocated whole and linked by pointer, as
// the declaring prototype settled.
type Element[I comparable, M, D, T any] struct {
	parent, first, last, next *Element[I, M, D, T]

	id       I
	name     string
	layout   Layout
	flags    flags
	material T

	size, minimum, maximum [2]length
	// padding, edge and pivot are indexed by axis, then start or end.
	padding, edge, pivot [2][2]length
	gap                  [2]length
	stretch, shrink      [2]float32
	align, childrenAlign [2]Alignment
	ratio                float32
	columns, rows        int

	visual   Visual[M, D]
	smallest MinimumSizeVisual[M]
	wrapped  HeightForWidthVisual[M]
	based    BaselineVisual[M]

	found found
}

// found is what the passes resolve, in framebuffer pixels.
type found struct {
	// fixed is an element's own exact number, and known any number it will
	// have that is known before a width is found; below zero means none.
	fixed, known [2]float32
	// containing is the parent's own exact number, which a relative value
	// counts against while the parent is sized.
	containing [2]float32
	// exact and floor are the size an element sizes its parent with, and the
	// least its content lets it be, padding included.
	exact, floor [2]float32
	// unwrapped is the exact height with nothing wrapped.
	unwrapped float32

	visualSize, visualMinimum [2]float32

	size, position [2]float32
	clip, children m.Rect

	baseline    float32
	hasBaseline bool
	// aligned is whether a row above lines e up on its baseline.
	aligned     bool
	line        int
	gridColumns int
	gridRows    int
	columnMajor bool
	hidden      bool
	// wraps is whether e or anything in it grows taller as it narrows.
	wraps bool
}

func (e *Element[I, M, D, T]) Name(name string) *Element[I, M, D, T] { e.name = name; return e }
func (e *Element[I, M, D, T]) ID(id I) *Element[I, M, D, T]          { e.id = id; return e }
func (e *Element[I, M, D, T]) Material(material T) *Element[I, M, D, T] {
	e.material = material
	return e
}

// Visual sets what e shows.
func (e *Element[I, M, D, T]) Visual(visual Visual[M, D]) *Element[I, M, D, T] {
	e.visual = visual
	e.smallest, _ = visual.(MinimumSizeVisual[M])
	e.wrapped, _ = visual.(HeightForWidthVisual[M])
	e.based, _ = visual.(BaselineVisual[M])
	return e
}

func (e *Element[I, M, D, T]) Children(children ...*Element[I, M, D, T]) *Element[I, M, D, T] {
	for _, child := range children {
		if child == nil {
			continue
		}
		if child.parent != nil {
			panic("engine: an element was given a second parent")
		}
		child.parent = e
		if e.last == nil {
			e.first = child
		} else {
			e.last.next = child
		}
		e.last = child
	}
	return e
}

func (e *Element[I, M, D, T]) Width(v float32) *Element[I, M, D, T] {
	e.size[X].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) Height(v float32) *Element[I, M, D, T] {
	e.size[Y].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) WidthRel(v float32) *Element[I, M, D, T] {
	e.size[X].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) HeightRel(v float32) *Element[I, M, D, T] {
	e.size[Y].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) MinWidth(v float32) *Element[I, M, D, T] {
	e.minimum[X].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) MinHeight(v float32) *Element[I, M, D, T] {
	e.minimum[Y].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) MaxWidth(v float32) *Element[I, M, D, T] {
	e.maximum[X].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) MaxHeight(v float32) *Element[I, M, D, T] {
	e.maximum[Y].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) MaxWidthRel(v float32) *Element[I, M, D, T] {
	e.maximum[X].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) MaxHeightRel(v float32) *Element[I, M, D, T] {
	e.maximum[Y].share = given(v)
	return e
}

// Padding takes one value, or top and bottom then left and right, or top,
// right, bottom and left, as v1's did.
func (e *Element[I, M, D, T]) Padding(values ...float32) *Element[I, M, D, T] {
	top, right := values[0], values[0]
	if len(values) > 1 {
		right = values[1]
	}
	bottom, left := top, right
	if len(values) > 2 {
		bottom = values[2]
	}
	if len(values) > 3 {
		left = values[3]
	}
	e.padding[X][0].pixels, e.padding[X][1].pixels = given(left), given(right)
	e.padding[Y][0].pixels, e.padding[Y][1].pixels = given(top), given(bottom)
	return e
}

func (e *Element[I, M, D, T]) GapX(v float32) *Element[I, M, D, T] {
	e.gap[X].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) GapY(v float32) *Element[I, M, D, T] {
	e.gap[Y].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) GapRelX(v float32) *Element[I, M, D, T] {
	e.gap[X].share = given(v)
	return e
}

func (e *Element[I, M, D, T]) Left(v float32) *Element[I, M, D, T] {
	e.edge[X][0].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) Right(v float32) *Element[I, M, D, T] {
	e.edge[X][1].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) Top(v float32) *Element[I, M, D, T] {
	e.edge[Y][0].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) Bottom(v float32) *Element[I, M, D, T] {
	e.edge[Y][1].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) LeftRel(v float32) *Element[I, M, D, T] {
	e.edge[X][0].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) TopRel(v float32) *Element[I, M, D, T] {
	e.edge[Y][0].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) PivotLeft(v float32) *Element[I, M, D, T] {
	e.pivot[X][0].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) PivotTop(v float32) *Element[I, M, D, T] {
	e.pivot[Y][0].pixels = given(v)
	return e
}
func (e *Element[I, M, D, T]) PivotLeftRel(v float32) *Element[I, M, D, T] {
	e.pivot[X][0].share = given(v)
	return e
}
func (e *Element[I, M, D, T]) PivotTopRel(v float32) *Element[I, M, D, T] {
	e.pivot[Y][0].share = given(v)
	return e
}

// Fill sets all four relative edges to zero, as v1's did.
func (e *Element[I, M, D, T]) Fill() *Element[I, M, D, T] {
	for axis := range e.edge {
		e.edge[axis][0].share = given(0)
		e.edge[axis][1].share = given(0)
	}
	return e
}

func (e *Element[I, M, D, T]) StretchX(w float32) *Element[I, M, D, T] { e.stretch[X] = w; return e }
func (e *Element[I, M, D, T]) StretchY(w float32) *Element[I, M, D, T] { e.stretch[Y] = w; return e }
func (e *Element[I, M, D, T]) ShrinkX(w float32) *Element[I, M, D, T]  { e.shrink[X] = w; return e }
func (e *Element[I, M, D, T]) ShrinkY(w float32) *Element[I, M, D, T]  { e.shrink[Y] = w; return e }
func (e *Element[I, M, D, T]) AlignX(a Alignment) *Element[I, M, D, T] { e.align[X] = a; return e }
func (e *Element[I, M, D, T]) AlignY(a Alignment) *Element[I, M, D, T] { e.align[Y] = a; return e }
func (e *Element[I, M, D, T]) ChildrenAlignmentX(a Alignment) *Element[I, M, D, T] {
	e.childrenAlign[X] = a
	return e
}
func (e *Element[I, M, D, T]) ChildrenAlignmentY(a Alignment) *Element[I, M, D, T] {
	e.childrenAlign[Y] = a
	return e
}

func (e *Element[I, M, D, T]) AspectRatio(r float32) *Element[I, M, D, T] { e.ratio = r; return e }
func (e *Element[I, M, D, T]) PreserveAspectRatio() *Element[I, M, D, T] {
	e.flags |= flagPreserveRatio
	return e
}
func (e *Element[I, M, D, T]) Columns(n int) *Element[I, M, D, T] { e.columns = n; return e }
func (e *Element[I, M, D, T]) Rows(n int) *Element[I, M, D, T]    { e.rows = n; return e }
func (e *Element[I, M, D, T]) Wrap() *Element[I, M, D, T]         { e.flags |= flagWrap; return e }
func (e *Element[I, M, D, T]) IgnoreLayout() *Element[I, M, D, T] {
	e.flags |= flagIgnoreLayout
	return e
}
func (e *Element[I, M, D, T]) IgnoreClip() *Element[I, M, D, T] { e.flags |= flagIgnoreClip; return e }
func (e *Element[I, M, D, T]) StayOnScreen() *Element[I, M, D, T] {
	e.flags |= flagStayOnScreen | flagIgnoreLayout
	return e
}
func (e *Element[I, M, D, T]) IgnoreVisualSize() *Element[I, M, D, T] {
	e.flags |= flagIgnoreVisual
	return e
}
func (e *Element[I, M, D, T]) IgnoreChildrenSize() *Element[I, M, D, T] {
	e.flags |= flagIgnoreChildren
	return e
}

// WithFloating hangs floating on anchor, out of its layout and its clip.
func WithFloating[I comparable, M, D, T any](anchor, floating *Element[I, M, D, T]) *Element[I, M, D, T] {
	return anchor.Children(floating.IgnoreLayout().IgnoreClip())
}

// Label names e for a dump.
func (e *Element[I, M, D, T]) Label() string { return e.name }

func (e *Element[I, M, D, T]) FirstChild() *Element[I, M, D, T] { return e.first }
func (e *Element[I, M, D, T]) Next() *Element[I, M, D, T]       { return e.next }
func (e *Element[I, M, D, T]) Drawn() bool                      { return !e.found.hidden }
func (e *Element[I, M, D, T]) Shows() Visual[M, D]              { return e.visual }
func (e *Element[I, M, D, T]) Kind() Layout                     { return e.layout }
