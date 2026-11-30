package ui

import (
	"cmp"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
)

// ColorParams are a colour panel's params.
type ColorParams struct {
	// Color is what the panel is filled with, the zero colour meaning white.
	Color m.Color
}

// Color answers the colour panel's visual and params, for Element.Visual to give an
// element that holds others a background:
//
//	tree.Vertical(children...).Visual(ui.Color(ui.ColorParams{Color: dark}))
//
// It covers the element's whole box, its padding too, with the element's Material, and
// gives it no size.
func Color(params ColorParams) (Visual[ColorParams], ColorParams) {
	return colorVisual{}, params
}

// colorVisual is the colour panel's visual.
type colorVisual struct{}

// DefaultSize answers none: a colour panel is as large as it is set to be.
func (colorVisual) DefaultSize(Measurer, ColorParams) m.Vec2 { return m.Vec2{} }

// Draw fills the element's box.
func (colorVisual) Draw(list canvas.CommandList, element DrawnElement, params ColorParams) {
	list.DrawShape(canvas.Shape{Kind: canvas.Fill, Rect: element.Box, Tint: cmp.Or(params.Color, m.White), Material: element.Material})
}
