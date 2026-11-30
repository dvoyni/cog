package ui

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
)

// SpriteFit is how a picture lies in a content box of another shape.
type SpriteFit uint8

const (
	// SpriteStretch stretches the picture over the content box.
	SpriteStretch SpriteFit = iota
	// SpriteContain shows all of it in its own shape, as large as fits, in the middle.
	SpriteContain
	// SpriteCover covers the content box with it in its own shape, as small as does,
	// its middle in the middle and what would lie outside cut off. It cuts an image
	// with a Converter by shares of what the Converter put out, as canvas.Crop does.
	SpriteCover
)

// fitPicture answers where a picture of pictureSize, in its own shape, lies about box,
// and what of it is cut off: all of box and nothing, where either has no area.
func (f SpriteFit) fitPicture(box m.Rect, pictureSize m.Vec2) (m.Rect, canvas.Crop) {
	if box.Width <= 0 || box.Height <= 0 || pictureSize.X <= 0 || pictureSize.Y <= 0 {
		return box, canvas.Crop{}
	}
	picture := m.Rect{Width: pictureSize.X, Height: pictureSize.Y}
	origin, scale := m.FitInside(picture, box, 0, 0)
	if f == SpriteCover {
		origin, scale = m.FitCover(picture, box, 0, 0)
	}
	size := pictureSize.MulS(scale)
	fitted := m.Rect{X: origin.X, Y: origin.Y, Width: size.X, Height: size.Y}
	// What lies outside box is cut off, half of it from each side.
	cutX := max(1-box.Width/size.X, 0) / 2
	cutY := max(1-box.Height/size.Y, 0) / 2
	return fitted, canvas.Crop{Left: cutX, Top: cutY, Right: cutX, Bottom: cutY}
}
