package ui

import "github.com/dvoyni/cog/libs/m"

// elementVisual is an element's visual with its params bound, which is how an
// element keeps one whatever the type of its params.
type elementVisual[M, D, T any] interface {
	defaultSize(measurer M) m.Vec2
	// minimumSize is zero for a visual that has no minimum.
	minimumSize(measurer M) m.Vec2
	// heightForWidth is false for a visual whose height needs no width.
	heightForWidth(measurer M, width float32) (float32, bool)
	// baseline is false for a visual that has none.
	baseline(measurer M, width, height float32) (float32, bool)
	draw(drawing D, element DrawnElement[M, T])
}

// boundVisual is a Visual and the params of one element.
type boundVisual[M, D, T, P any] struct {
	visual Visual[M, D, T, P]
	params P
}

func (bound *boundVisual[M, D, T, P]) defaultSize(measurer M) m.Vec2 {
	return bound.visual.DefaultSize(measurer, bound.params)
}

func (bound *boundVisual[M, D, T, P]) minimumSize(measurer M) m.Vec2 {
	if visual, ok := bound.visual.(MinimumSizeVisual[M, P]); ok {
		return visual.MinimumSize(measurer, bound.params)
	}
	return m.Vec2{}
}

func (bound *boundVisual[M, D, T, P]) heightForWidth(measurer M, width float32) (float32, bool) {
	if visual, ok := bound.visual.(HeightForWidthVisual[M, P]); ok {
		return visual.HeightForWidth(measurer, bound.params, width), true
	}
	return 0, false
}

func (bound *boundVisual[M, D, T, P]) baseline(measurer M, width, height float32) (float32, bool) {
	if visual, ok := bound.visual.(BaselineVisual[M, P]); ok {
		return visual.Baseline(measurer, bound.params, width, height)
	}
	return 0, false
}

func (bound *boundVisual[M, D, T, P]) draw(drawing D, element DrawnElement[M, T]) {
	bound.visual.Draw(drawing, element, bound.params)
}
