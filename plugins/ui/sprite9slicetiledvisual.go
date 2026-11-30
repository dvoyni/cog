package ui

import (
	"cmp"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Insets are distances in from each side of a rectangle, as canvas's are.
type Insets = canvas.Insets

// Sprite9SliceImages are the nine pictures a tiled nine-slice is made of, the zero image
// being white, but for a zero Center, which is left empty.
//
// A picture tiles without seams where its canvas.ImageOptions' Wrap says it does: X for
// Top and Bottom, Y for Left and Right, and both for Center. Along an axis it does not
// wrap, each tile's edge meets the next unblended.
type Sprite9SliceImages struct {
	Center                   canvas.Image
	Top, Right, Bottom, Left canvas.Image
	TopLeft, TopRight        canvas.Image
	BottomRight, BottomLeft  canvas.Image
}

// Sprite9SliceTiledParams are a tiled nine-slice's params.
type Sprite9SliceTiledParams struct {
	Images Sprite9SliceImages
	// Insets are the sizes of the sides in texels. A zero one is a corner picture's:
	// TopLeft's for Left and Top, and BottomRight's for Right and Bottom. One below zero
	// is none.
	Insets Insets
	// Scale is how many units a texel of the insets and of the tiles is, zero or less
	// meaning 1.
	Scale float32
	// Tint multiplies the pictures' colours, the zero colour leaving them as painted.
	Tint m.Color
	// Filter is how their texels are read, zero meaning canvas's Config.DefaultFilter.
	Filter canvas.Filter
}

// Sprite9SliceTiled answers a tiled nine-slice's visual and params, for Element.Visual to
// give an element that holds others a background.
//
// It covers the element's whole box, its padding too, with the element's Material: a
// picture stretched over each corner, one repeated along each side and stretched across
// it, and one repeated both ways in the middle. It asks for the size of its insets, and
// is not shrunk below it; where a size set makes the box smaller, the insets of two sides
// shrink in their ratio until they meet. A corner canvas cannot read gives no inset, and
// canvas reports it.
func Sprite9SliceTiled(params Sprite9SliceTiledParams) (Visual[Sprite9SliceTiledParams], Sprite9SliceTiledParams) {
	return sprite9SliceTiledVisual{}, params
}

// sprite9SliceTiledVisual is a tiled nine-slice's visual.
type sprite9SliceTiledVisual struct{}

var _ engine.MinimumSizeVisual[Measurer, Sprite9SliceTiledParams] = sprite9SliceTiledVisual{}

// DefaultSize answers the size of the insets together.
func (v sprite9SliceTiledVisual) DefaultSize(measurer Measurer, params Sprite9SliceTiledParams) m.Vec2 {
	insets := v.findInsets(measurer, params)
	return m.Vec2{X: insets.Left + insets.Right, Y: insets.Top + insets.Bottom}
}

// MinimumSize answers the size of the insets too.
func (v sprite9SliceTiledVisual) MinimumSize(measurer Measurer, params Sprite9SliceTiledParams) m.Vec2 {
	return v.DefaultSize(measurer, params)
}

// Draw draws the pictures over the element's box.
func (v sprite9SliceTiledVisual) Draw(list canvas.CommandList, element DrawnElement, params Sprite9SliceTiledParams) {
	insets := v.findInsets(element.Measurer, params)
	columns := splitLength(element.Box.Width, insets.Left, insets.Right)
	rows := splitLength(element.Box.Height, insets.Top, insets.Bottom)
	pictures := [3][3]canvas.Sprite{
		{{Image: params.Images.TopLeft}, {Image: params.Images.Top, DrawMode: canvas.TiledX}, {Image: params.Images.TopRight}},
		{{Image: params.Images.Left, DrawMode: canvas.TiledY}, {Image: params.Images.Center, DrawMode: canvas.Tiled}, {Image: params.Images.Right, DrawMode: canvas.TiledY}},
		{{Image: params.Images.BottomLeft}, {Image: params.Images.Bottom, DrawMode: canvas.TiledX}, {Image: params.Images.BottomRight}},
	}
	for row := range pictures {
		for column, sprite := range pictures[row] {
			if row == 1 && column == 1 && sprite.Image == (canvas.Image{}) {
				continue
			}
			sprite.Tint = params.Tint
			sprite.Filter = params.Filter
			sprite.TexelScale = params.Scale
			bounds := m.Rect{
				X:      element.Box.X + columns[column],
				Y:      element.Box.Y + rows[row],
				Width:  columns[column+1] - columns[column],
				Height: rows[row+1] - rows[row],
			}
			drawSprite(list, element, sprite, bounds)
		}
	}
}

// findInsets answers the insets of params in units, those of zero taken from the corner pictures.
func (sprite9SliceTiledVisual) findInsets(measurer Measurer, params Sprite9SliceTiledParams) Insets {
	var topLeft, bottomRight m.Vec2
	// The zero image, white, has a size of one texel, which is no corner's.
	if params.Images.TopLeft != (canvas.Image{}) && (params.Insets.Left == 0 || params.Insets.Top == 0) {
		topLeft = measurer.ImageSize(params.Images.TopLeft)
	}
	if params.Images.BottomRight != (canvas.Image{}) && (params.Insets.Right == 0 || params.Insets.Bottom == 0) {
		bottomRight = measurer.ImageSize(params.Images.BottomRight)
	}
	scale := resolveScale(params.Scale)
	return Insets{
		Left:   max(cmp.Or(params.Insets.Left, topLeft.X), 0) * scale,
		Top:    max(cmp.Or(params.Insets.Top, topLeft.Y), 0) * scale,
		Right:  max(cmp.Or(params.Insets.Right, bottomRight.X), 0) * scale,
		Bottom: max(cmp.Or(params.Insets.Bottom, bottomRight.Y), 0) * scale,
	}
}

// splitLength answers where the three parts of a length begin, and where the last ends:
// leading and trailing at its ends, shrunk in their ratio where they would overlap, and
// what is left between.
func splitLength(length, leading, trailing float32) [4]float32 {
	if total := leading + trailing; total > length {
		leading *= length / total
		trailing = length - leading
	}
	return [4]float32{0, leading, length - trailing, length}
}
