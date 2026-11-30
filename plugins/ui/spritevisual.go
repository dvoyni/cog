package ui

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
)

// SpriteParams are an image's params.
type SpriteParams struct {
	// Image is the picture, whose options are its own. Its pivot moves nothing: it is
	// placed by its element's content box.
	Image canvas.Image
	// Frame is the frame of Image's sheet that is shown, counted along its rows.
	Frame uint32
	// Scale is how many units a texel is in the size the image asks for, zero or less
	// meaning 1. How it is drawn in the size it gets is Fit's.
	Scale float32
	// Tint multiplies the picture's colours, the zero colour leaving it as painted.
	Tint m.Color
	// Filter is how its texels are read, zero meaning canvas's Config.DefaultFilter.
	Filter canvas.Filter
	// Fit is how it lies in a content box of another shape.
	Fit SpriteFit
	// Rotation turns it clockwise about the middle of the content box, in radians. It
	// changes no size, and what is turned past the box shows.
	Rotation float32
	// FlipX mirrors it left to right.
	FlipX bool
}

// Sprite answers an image's visual and params, for Element.Visual to give an element
// declared otherwise. Tree.Image declares one, which keeps the picture's shape too.
//
// It draws in the element's content box, with the element's Material, and asks for the
// picture's size in texels, times Scale. An image canvas cannot read asks for none, and
// canvas reports it. It shrinks to nothing, having no minimum.
func Sprite(params SpriteParams) (Visual[SpriteParams], SpriteParams) {
	return spriteVisual{}, params
}

// spriteVisual is an image's visual.
type spriteVisual struct{}

// DefaultSize answers the picture's size, scaled.
func (spriteVisual) DefaultSize(measurer Measurer, params SpriteParams) m.Vec2 {
	return measurer.ImageSize(params.Image).MulS(resolveScale(params.Scale))
}

// Draw draws the picture in the element's content box.
func (spriteVisual) Draw(list canvas.CommandList, element DrawnElement, params SpriteParams) {
	sprite := canvas.Sprite{
		Image:  params.Image,
		Frame:  params.Frame,
		Tint:   params.Tint,
		Filter: params.Filter,
		Clip:   element.ContentClip.Or(m.Rect{}),
	}
	bounds := element.ContentBox
	if params.Fit != SpriteStretch {
		bounds, sprite.Crop = params.Fit.fitPicture(bounds, element.Measurer.ImageSize(params.Image))
	}
	if params.Rotation != 0 || params.FlipX {
		mirroring := m.Vec2{X: 1, Y: 1}
		if params.FlipX {
			mirroring.X = -1
		}
		sprite.Transform = m.TRS2x3(m.Vec2{}, params.Rotation, mirroring)
	}
	drawSprite(list, element, sprite, bounds)
}

// drawSprite draws sprite over bounds, whatever its image's pivot, with the material of
// element. Its Transform turns it about the middle of bounds. Bounds of no area show
// nothing.
func drawSprite(list canvas.CommandList, element DrawnElement, sprite canvas.Sprite, bounds m.Rect) {
	// canvas reads a size of zero as the image's own.
	if bounds.Width <= 0 || bounds.Height <= 0 {
		return
	}
	size := bounds.Size()
	pivot := element.Measurer.ImagePivot(sprite.Image)
	pivotFromMiddle := pivot.Fraction.Mul(size)
	// Most pivots take no texels, and then no size is looked up.
	if pivot.Texels != (m.Vec2{}) {
		if imageSize := element.Measurer.ImageSize(sprite.Image); imageSize.X > 0 && imageSize.Y > 0 {
			pivotFromMiddle = pivotFromMiddle.Add(pivot.Texels.Mul(size.Div(imageSize)))
		}
	}
	turn := sprite.Transform
	if turn == (m.Mat2x3{}) {
		turn = m.Translation2x3(0, 0)
	}
	middle := bounds.Center()
	place := m.Translation2x3(middle.X, middle.Y)
	sprite.Size = size
	sprite.Transform = place.Mul(turn).Mul(m.Translation2x3(pivotFromMiddle.X, pivotFromMiddle.Y))
	sprite.Material = element.Material
	list.DrawSprite(sprite)
}

// resolveScale answers the scale a visual's params give, one for zero or less.
func resolveScale(scale float32) float32 {
	if scale > 0 {
		return scale
	}
	return 1
}
