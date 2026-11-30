package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// frameImages are nine pictures of a tiled nine-slice, the sides and the middle wrapped,
// told apart by their options. The upper left corner is of 5 by 7 texels and the lower
// right of 3 by 4.
var frameImages = ui.Sprite9SliceImages{
	Center:      canvas.ImageFromFile("wide.png", canvas.ImageOptions{Wrap: canvas.WrapBoth}),
	Top:         canvas.ImageFromFile("wide.png", canvas.ImageOptions{Wrap: canvas.WrapX}),
	Right:       canvas.ImageFromFile("wide.png", canvas.ImageOptions{Wrap: canvas.WrapY}),
	Bottom:      canvas.ImageFromFile("panel.png", canvas.ImageOptions{Wrap: canvas.WrapX}),
	Left:        canvas.ImageFromFile("panel.png", canvas.ImageOptions{Wrap: canvas.WrapY}),
	TopLeft:     canvas.ImageFromFile("topleft.png"),
	TopRight:    canvas.ImageFromFile("wide.png"),
	BottomRight: canvas.ImageFromFile("bottomright.png"),
	BottomLeft:  canvas.ImageFromFile("panel.png"),
}

func TestATiledNineSliceRepeatsEachEdgeAlongItsSideAndCoversTheWholeBox(t *testing.T) {
	h := newPictureHarness(t)
	params := ui.Sprite9SliceTiledParams{
		Images: frameImages,
		Insets: ui.Insets{Top: 2, Right: 3, Bottom: 4, Left: 5},
		Scale:  2,
		Tint:   green,
		Filter: canvas.FilterNearest,
	}
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Image9SliceTiled(params).ID(1).Left(2).Top(3).Width(100).Height(50).Padding(16))
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{X: 2, Y: 3, Width: 100, Height: 50})
	makeSprite := func(image canvas.Image, drawMode canvas.DrawMode, bounds m.Rect) canvas.Sprite {
		middle := bounds.Center()
		return canvas.Sprite{
			Image:      image,
			Size:       bounds.Size(),
			Transform:  m.Translation2x3(middle.X, middle.Y),
			Tint:       green,
			Filter:     canvas.FilterNearest,
			DrawMode:   drawMode,
			TexelScale: 2,
		}
	}
	expectSprites(t, h,
		makeSprite(frameImages.TopLeft, canvas.Stretched, m.Rect{X: 2, Y: 3, Width: 10, Height: 4}),
		makeSprite(frameImages.Top, canvas.TiledX, m.Rect{X: 12, Y: 3, Width: 84, Height: 4}),
		makeSprite(frameImages.TopRight, canvas.Stretched, m.Rect{X: 96, Y: 3, Width: 6, Height: 4}),
		makeSprite(frameImages.Left, canvas.TiledY, m.Rect{X: 2, Y: 7, Width: 10, Height: 38}),
		makeSprite(frameImages.Center, canvas.Tiled, m.Rect{X: 12, Y: 7, Width: 84, Height: 38}),
		makeSprite(frameImages.Right, canvas.TiledY, m.Rect{X: 96, Y: 7, Width: 6, Height: 38}),
		makeSprite(frameImages.BottomLeft, canvas.Stretched, m.Rect{X: 2, Y: 45, Width: 10, Height: 8}),
		makeSprite(frameImages.Bottom, canvas.TiledX, m.Rect{X: 12, Y: 45, Width: 84, Height: 8}),
		makeSprite(frameImages.BottomRight, canvas.Stretched, m.Rect{X: 96, Y: 45, Width: 6, Height: 8}),
	)
}

func TestATiledNineSliceAsksForItsInsetsAndIsNotShrunkBelowThem(t *testing.T) {
	corners := ui.Sprite9SliceImages{TopLeft: frameImages.TopLeft, BottomRight: frameImages.BottomRight}
	for _, test := range []struct {
		name   string
		params ui.Sprite9SliceTiledParams
		want   m.Vec2
	}{
		{"its corners'", ui.Sprite9SliceTiledParams{Images: corners, Scale: 2}, m.Vec2{X: 16, Y: 22}},
		{"set and turned off", ui.Sprite9SliceTiledParams{Images: corners, Scale: 2, Insets: ui.Insets{Top: 2, Right: 4, Bottom: -1, Left: -1}}, m.Vec2{X: 8, Y: 4}},
		{"some of both", ui.Sprite9SliceTiledParams{Images: corners, Insets: ui.Insets{Left: 10, Bottom: 20}}, m.Vec2{X: 13, Y: 27}},
		{"white corners'", ui.Sprite9SliceTiledParams{}, m.Vec2{}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newPictureHarness(t)
			h.Declare(func(tree tree) {
				tree.Add(0,
					tree.Image9SliceTiled(test.params).ID(1),
					tree.Horizontal(tree.Image9SliceTiled(test.params).ID(2).Width(50)).Width(2),
				)
			})

			h.Step()

			expectRect(t, h, 1, m.Rect{Width: test.want.X, Height: test.want.Y})
			expectRect(t, h, 2, m.Rect{Width: max(test.want.X, 2), Height: test.want.Y})
		})
	}
}

func TestATiledNineSliceWithNoCentreDrawsItsBorderWhiteWhereItHasNoPictures(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{
			Insets: ui.Insets{Top: 2, Right: 2, Bottom: 2, Left: 2},
			Tint:   blue,
		}).Width(20).Height(10))
	})

	h.Step()

	sprites := drawnSprites(t, h)
	if len(sprites) != 8 {
		t.Fatalf("drew %d pictures, want the 8 of the border", len(sprites))
	}
	for _, sprite := range sprites {
		if sprite.Image != (canvas.Image{}) || sprite.Tint != blue {
			t.Errorf("drew %+v, want white tinted blue", sprite)
		}
	}
}

func TestATiledNineSlicesCornersShrinkInTheirRatioUntilTheyMeet(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{
			Images: frameImages,
			Insets: ui.Insets{Top: 2, Right: 10, Bottom: 2, Left: 30},
		}).Width(20).MaxWidth(20).Height(10))
	})

	h.Step()

	sprites := drawnSprites(t, h)
	// Nothing is left between them for the top, the middle and the bottom.
	if len(sprites) != 6 {
		t.Fatalf("drew %d pictures, want 6", len(sprites))
	}
	if left, right := sprites[0].Size.X, sprites[1].Size.X; left != 15 || right != 5 {
		t.Errorf("the corners are %v and %v wide, want 15 and 5", left, right)
	}
}
