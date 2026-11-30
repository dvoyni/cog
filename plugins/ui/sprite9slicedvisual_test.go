package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// panelImage is of 12 by 12 texels, cut by insets of its own on each side.
var panelImage = canvas.ImageFromFile("panel.png", canvas.ImageOptions{Slice: canvas.Insets{Left: 1, Top: 2, Right: 3, Bottom: 4}, Pivot: canvas.PivotTopLeft})

func TestANineSliceCoversTheWholeBoxPaddingAndAll(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(tree.NewElement().Width(30).Height(20)).ID(1).Left(2).Top(3).Padding(16).Visual(ui.Sprite9Sliced(ui.Sprite9SlicedParams{
			Image:  panelImage,
			Scale:  2,
			Tint:   red,
			Filter: canvas.FilterNearest,
		})))
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{X: 2, Y: 3, Width: 62, Height: 52})
	expectSprites(t, h, canvas.Sprite{
		Image:      panelImage,
		Size:       m.Vec2{X: 62, Y: 52},
		Transform:  m.Translation2x3(2, 3),
		Tint:       red,
		Filter:     canvas.FilterNearest,
		DrawMode:   canvas.Sliced,
		TexelScale: 2,
	})
}

func TestANineSliceAsksForItsCornersAndIsNotShrunkBelowThem(t *testing.T) {
	h := newPictureHarness(t)
	// They meet past the picture, which canvas draws them shrunk to.
	overlapping := canvas.ImageFromFile("panel.png", canvas.ImageOptions{Slice: canvas.Insets{Left: 10, Top: -5, Right: 10, Bottom: 4}})
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}).ID(1),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage, Scale: 3}).ID(2).Padding(1),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: overlapping}).ID(3),
			tree.Horizontal(tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}).ID(4).Width(50)).Width(2),
		)
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 4, Height: 6})
	expectRect(t, h, 2, m.Rect{Width: 14, Height: 20})
	expectRect(t, h, 3, m.Rect{Width: 12, Height: 4})
	expectRect(t, h, 4, m.Rect{Width: 4, Height: 6})
}
