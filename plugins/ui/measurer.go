package ui

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Measurer is what a visual is measured with, and, as DrawnElement's, draws with. It
// is valid only during the call it is given to.
type Measurer struct {
	fonts  canvas.FontLibrary
	assets canvas.Assets
}

// LayOutText answers text laid out and measured, as canvas.FontLibrary's Layout does:
// from the cache it is drawn from, so text measured each update is shaped once. A
// WrapWidth of zero wraps nothing, so a visual whose text wraps in a width of zero gives
// the least above it.
func (measurer Measurer) LayOutText(text canvas.Text) canvas.TextLayout {
	return measurer.fonts.Layout(text)
}

// ImageSize answers image's size in texels, as canvas.Assets.ImageSize does: its sheet's
// frames', where it has one. It is zero for an image canvas cannot read, which canvas
// reports.
func (measurer Measurer) ImageSize(image canvas.Image) m.Vec2 {
	size, _ := measurer.assets.ImageSize(image)
	return size
}

// ImageSlice answers image's slice insets in texels, as canvas.Assets.ImageSlice does.
func (measurer Measurer) ImageSlice(image canvas.Image) canvas.Insets {
	return measurer.assets.ImageSlice(image)
}

// ImagePivot answers image's pivot, as canvas.Assets.ImagePivot does.
func (measurer Measurer) ImagePivot(image canvas.Image) canvas.Pivot {
	return measurer.assets.ImagePivot(image)
}
