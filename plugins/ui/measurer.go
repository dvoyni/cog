package ui

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
)

// Measurer is what a visual is measured with, and, as DrawnElement's, draws with. It
// is valid only during the call it is given to.
type Measurer struct {
	assets canvas.Assets
}

// ImageSize answers image's size in texels, as canvas.Assets.ImageSize does: its sheet's
// frames', where it has one. It is zero for an image canvas cannot read, which canvas
// reports.
func (r Measurer) ImageSize(image canvas.Image) m.Vec2 {
	size, _ := r.assets.ImageSize(image)
	return size
}

// ImageSlice answers image's slice insets in texels, as canvas.Assets.ImageSlice does.
func (r Measurer) ImageSlice(image canvas.Image) canvas.Insets {
	return r.assets.ImageSlice(image)
}

// ImagePivot answers image's pivot, as canvas.Assets.ImagePivot does.
func (r Measurer) ImagePivot(image canvas.Image) canvas.Pivot {
	return r.assets.ImagePivot(image)
}
