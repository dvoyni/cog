package ui

import (
	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Sprite9SlicedParams are a nine-slice's params.
type Sprite9SlicedParams struct {
	// Image is the picture cut into nine. The insets it is cut by and whether its
	// centre is left empty are its options, canvas.ImageOptions' Slice and SliceHollow,
	// and its pivot moves nothing.
	Image canvas.Image
	// Scale is how many units a texel of the corners is, zero or less meaning 1.
	Scale float32
	// Tint multiplies the picture's colours, the zero colour leaving it as painted.
	Tint m.Color
	// Filter is how its texels are read, zero meaning canvas's Config.DefaultFilter.
	Filter canvas.Filter
}

// Sprite9Sliced answers a nine-slice's visual and params, for Element.Visual to give an
// element that holds others a background:
//
//	tree.Vertical(children...).Padding(12).Visual(ui.Sprite9Sliced(ui.Sprite9SlicedParams{Image: panel}))
//
// It covers the element's whole box, its padding too, with the element's Material,
// keeping the corners at their size and stretching the rest. It asks for the size of its
// corners, and is not shrunk below it. An image canvas cannot read asks for none, and
// canvas reports it.
func Sprite9Sliced(params Sprite9SlicedParams) (Visual[Sprite9SlicedParams], Sprite9SlicedParams) {
	return sprite9SlicedVisual{}, params
}

// sprite9SlicedVisual is a nine-slice's visual.
type sprite9SlicedVisual struct{}

var _ engine.MinimumSizeVisual[Measurer, Sprite9SlicedParams] = sprite9SlicedVisual{}

// DefaultSize answers the size of the corners together.
func (sprite9SlicedVisual) DefaultSize(measurer Measurer, params Sprite9SlicedParams) m.Vec2 {
	insets := measurer.ImageSlice(params.Image)
	// Insets that meet past the picture are drawn shrunk to it.
	pictureSize := measurer.ImageSize(params.Image)
	corners := m.Vec2{
		X: min(insets.Left+insets.Right, pictureSize.X),
		Y: min(insets.Top+insets.Bottom, pictureSize.Y),
	}
	return corners.MulS(resolveScale(params.Scale))
}

// MinimumSize answers the size of the corners too.
func (v sprite9SlicedVisual) MinimumSize(measurer Measurer, params Sprite9SlicedParams) m.Vec2 {
	return v.DefaultSize(measurer, params)
}

// Draw draws the picture over the element's box.
func (sprite9SlicedVisual) Draw(list canvas.CommandList, element DrawnElement, params Sprite9SlicedParams) {
	sprite := canvas.Sprite{
		Image:      params.Image,
		Tint:       params.Tint,
		Filter:     params.Filter,
		DrawMode:   canvas.Sliced,
		TexelScale: params.Scale,
	}
	drawSprite(list, element, sprite, element.Box)
}
