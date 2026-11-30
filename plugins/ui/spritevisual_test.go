package ui_test

import (
	"math"
	"testing"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

// wideImage is of 20 by 10 texels, and wideSheet the same picture as two frames of 10 by
// 10.
var (
	wideImage = canvas.ImageFromFile("wide.png")
	wideSheet = canvas.ImageFromFile("wide.png", canvas.ImageOptions{Sheet: canvas.Grid{Columns: 2}})
)

// stepSprite steps h with one element, of an image of params, 10 to the right and 20
// down, as arrange leaves it.
func stepSprite(h *uitest.Harness[gameID], params ui.SpriteParams, arrange func(image element)) {
	h.Declare(func(tree tree) {
		image := tree.Image(params).ID(1).Left(10).Top(20)
		arrange(image)
		tree.Add(0, image)
	})
	h.Step()
}

// leaveAsItIs arranges nothing of an image stepSprite declares.
func leaveAsItIs(element) {}

func TestAnImagesScaleCountsInTheSizeItAsksForAlone(t *testing.T) {
	h := newPictureHarness(t)

	for scale, want := range map[float32]m.Vec2{0: {X: 20, Y: 10}, 2: {X: 40, Y: 20}, 0.5: {X: 10, Y: 5}, -1: {X: 20, Y: 10}} {
		stepSprite(h, ui.SpriteParams{Image: wideImage, Scale: scale}, leaveAsItIs)

		expectRect(t, h, 1, m.Rect{X: 10, Y: 20, Width: want.X, Height: want.Y})
	}

	// A size set leaves nothing for it to do.
	stepSprite(h, ui.SpriteParams{Image: wideImage, Scale: 2}, func(image element) { image.Width(80).Height(30) })

	expectSprites(t, h, canvas.Sprite{Image: wideImage, Size: m.Vec2{X: 80, Y: 30}, Transform: m.Translation2x3(50, 35)})
}

func TestAnImageIsSizedByItsSheetsFrameAndDrawsTheOneAskedFor(t *testing.T) {
	h := newPictureHarness(t)

	stepSprite(h, ui.SpriteParams{Image: wideSheet, Frame: 1}, leaveAsItIs)

	expectRect(t, h, 1, m.Rect{X: 10, Y: 20, Width: 10, Height: 10})
	expectSprites(t, h, canvas.Sprite{Image: wideSheet, Frame: 1, Size: m.Vec2{X: 10, Y: 10}, Transform: m.Translation2x3(15, 25)})
}

func TestAnImageDrawsInsideItsPadding(t *testing.T) {
	h := newPictureHarness(t)

	stepSprite(h, ui.SpriteParams{Image: wideImage}, func(image element) { image.Padding(1, 2, 3, 4) })

	expectRect(t, h, 1, m.Rect{X: 10, Y: 20, Width: 26, Height: 14})
	expectSprites(t, h, canvas.Sprite{Image: wideImage, Size: m.Vec2{X: 20, Y: 10}, Transform: m.Translation2x3(24, 26)})
}

func TestAnImageKeepsItsShapeWhereItIsStretchedOrShrunk(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Horizontal(tree.Image(ui.SpriteParams{Image: wideImage}).ID(1)).Height(30).ChildrenAlignmentY(ui.AlignStretch),
			tree.Horizontal(tree.Image(ui.SpriteParams{Image: wideImage}).ID(2)).Width(8),
			// The visual alone keeps none.
			tree.NewElement().Visual(ui.Sprite(ui.SpriteParams{Image: wideImage})).ID(3).Height(30),
		)
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 60, Height: 30})
	expectRect(t, h, 2, m.Rect{Width: 8, Height: 4})
	expectRect(t, h, 3, m.Rect{Width: 20, Height: 30})
}

func TestAnImageFitsItsContentBoxAsAskedTo(t *testing.T) {
	for _, test := range []struct {
		name          string
		fit           ui.SpriteFit
		width, height float32
		want          canvas.Sprite
	}{
		{"stretched", ui.SpriteStretch, 40, 40, canvas.Sprite{Size: m.Vec2{X: 40, Y: 40}, Transform: m.Translation2x3(30, 40)}},
		{"contained in a taller box", ui.SpriteContain, 40, 40, canvas.Sprite{Size: m.Vec2{X: 40, Y: 20}, Transform: m.Translation2x3(30, 40)}},
		{"contained in a wider box", ui.SpriteContain, 80, 20, canvas.Sprite{Size: m.Vec2{X: 40, Y: 20}, Transform: m.Translation2x3(50, 30)}},
		{"covering a taller box", ui.SpriteCover, 40, 40, canvas.Sprite{Size: m.Vec2{X: 80, Y: 40}, Crop: canvas.Crop{Left: 0.25, Right: 0.25}, Transform: m.Translation2x3(30, 40)}},
		{"covering a wider box", ui.SpriteCover, 80, 20, canvas.Sprite{Size: m.Vec2{X: 80, Y: 40}, Crop: canvas.Crop{Top: 0.25, Bottom: 0.25}, Transform: m.Translation2x3(50, 30)}},
		{"covering a box of its shape", ui.SpriteCover, 40, 20, canvas.Sprite{Size: m.Vec2{X: 40, Y: 20}, Transform: m.Translation2x3(30, 30)}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newPictureHarness(t)

			stepSprite(h, ui.SpriteParams{Image: wideImage, Fit: test.fit}, func(image element) {
				image.Width(test.width).Height(test.height)
			})

			test.want.Image = wideImage
			expectSprites(t, h, test.want)
		})
	}
}

func TestAnImagesTintAndFilterReachItAsGivenAndNoTintLeavesItAsPainted(t *testing.T) {
	h := newPictureHarness(t)
	want := canvas.Sprite{Image: wideImage, Size: m.Vec2{X: 20, Y: 10}, Transform: m.Translation2x3(20, 25)}

	stepSprite(h, ui.SpriteParams{Image: wideImage}, leaveAsItIs)

	// canvas draws the zero tint as white, which its multiply leaves a colour by.
	expectSprites(t, h, want)

	want.Tint = m.Color{R: 0.1, G: 0.2, B: 0.3, A: 0.4}
	want.Filter = canvas.FilterNearest
	stepSprite(h, ui.SpriteParams{Image: wideImage, Tint: want.Tint, Filter: want.Filter}, leaveAsItIs)

	expectSprites(t, h, want)
}

func TestAnImageTurnsAndMirrorsAboutTheMiddleOfItsContentBox(t *testing.T) {
	h := newPictureHarness(t)
	upperCorners := [2]m.Vec2{{X: -10, Y: -5}, {X: 10, Y: -5}}

	for _, test := range []struct {
		params ui.SpriteParams
		// want are where the picture's upper corners lie.
		want [2]m.Vec2
	}{
		{ui.SpriteParams{}, [2]m.Vec2{{X: 10, Y: 20}, {X: 30, Y: 20}}},
		{ui.SpriteParams{FlipX: true}, [2]m.Vec2{{X: 30, Y: 20}, {X: 10, Y: 20}}},
		{ui.SpriteParams{Rotation: math.Pi / 2}, [2]m.Vec2{{X: 25, Y: 15}, {X: 25, Y: 35}}},
		{ui.SpriteParams{Rotation: math.Pi / 2, FlipX: true}, [2]m.Vec2{{X: 25, Y: 35}, {X: 25, Y: 15}}},
	} {
		test.params.Image = wideImage
		stepSprite(h, test.params, leaveAsItIs)

		expectRect(t, h, 1, m.Rect{X: 10, Y: 20, Width: 20, Height: 10})
		sprite := drawnSprites(t, h)[0]
		for index, corner := range upperCorners {
			if got := sprite.Transform.TransformPoint(corner); got.Distance(test.want[index]) > 1e-4 {
				t.Errorf("drawn with %+v, the picture's upper corner %d lies at %v, want %v", test.params, index, got, test.want[index])
			}
		}
	}
}

func TestAnImagesOwnPivotMovesNothing(t *testing.T) {
	h := newPictureHarness(t)

	for _, pivot := range []canvas.Pivot{
		canvas.PivotTopLeft,
		canvas.PivotBottom,
		{Fraction: m.Vec2{X: 0.25}, Texels: m.Vec2{X: 3, Y: -2}},
	} {
		pivoted := canvas.ImageFromFile("wide.png", canvas.ImageOptions{Pivot: pivot})
		stepSprite(h, ui.SpriteParams{Image: pivoted, Rotation: math.Pi / 2, FlipX: true}, func(image element) {
			image.Width(40).Height(40)
		})

		// Where the middle is from the pivot, at two units to a texel across and
		// four down.
		middle := m.Vec2{X: -40*pivot.Fraction.X - 2*pivot.Texels.X, Y: -40*pivot.Fraction.Y - 4*pivot.Texels.Y}
		transform := drawnSprites(t, h)[0].Transform
		if got, want := transform.TransformPoint(middle), (m.Vec2{X: 30, Y: 40}); got.Distance(want) > 1e-4 {
			t.Errorf("pivoted at %+v, the picture's middle lies at %v, want %v", pivot, got, want)
		}
	}
}

func TestAMissingImageMeasuresZeroAndIsReportedOnce(t *testing.T) {
	h := newPictureHarness(t)
	h.Harness.ExpectReport(canvas.ReportKindImageHeaderUnread)
	missingImage := canvas.ImageFromFile("missing.png")
	missingPanel := canvas.ImageFromFile("missing.png", canvas.ImageOptions{Slice: canvas.Insets{Left: 4, Top: 4, Right: 4, Bottom: 4}})
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Image(ui.SpriteParams{Image: missingImage}).ID(1),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: missingPanel}).ID(2),
			tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{
				Images: ui.Sprite9SliceImages{TopLeft: missingImage, BottomRight: missingImage},
			}).ID(3),
		)
	})

	h.Step()
	h.Step()

	for id := range gameID(3) {
		expectRect(t, h, id+1, m.Rect{})
	}
	// canvas would draw a sprite of no size as large as its image.
	expectSprites(t, h)
	if reports := h.Harness.Reports(); len(reports) != 1 {
		t.Errorf("reported %v, want the missing file once", reports)
	}
}

func TestMeasureCountsAnImagesSize(t *testing.T) {
	var image, inRow, nineSlice, tiled m.Vec2
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		available := m.Vec2{X: 1000, Y: 1000}
		image = tree.Measure(tree.Image(ui.SpriteParams{Image: wideImage, Scale: 2}).Padding(1), available)
		inRow = tree.Measure(tree.Horizontal(tree.Image(ui.SpriteParams{Image: wideImage}), tree.Image(ui.SpriteParams{Image: wideSheet})), available)
		nineSlice = tree.Measure(tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}), available)
		tiled = tree.Measure(tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: frameImages}), available)
	})

	h.Step()

	if want := (m.Vec2{X: 42, Y: 22}); image != want {
		t.Errorf("an image measures %v, want %v", image, want)
	}
	if want := (m.Vec2{X: 30, Y: 10}); inRow != want {
		t.Errorf("a row of two measures %v, want %v", inRow, want)
	}
	if want := (m.Vec2{X: 4, Y: 6}); nineSlice != want {
		t.Errorf("a nine-slice measures %v, want its corners, %v", nineSlice, want)
	}
	if want := (m.Vec2{X: 8, Y: 11}); tiled != want {
		t.Errorf("a tiled nine-slice measures %v, want its corners, %v", tiled, want)
	}
}

func TestAnImageDrawsThePictureOfItsStateInTheBoxOfItsOwn(t *testing.T) {
	h := newPictureHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Horizontal(
			tree.Image(ui.SpriteParams{Image: wideImage}).ID(1).State(ui.VisualStateFlagHovered, 0).
				StateParams(ui.VisualStateFlagHovered, ui.SpriteParams{Image: wideSheet, Frame: 1, Fit: ui.SpriteContain, Tint: blue}).
				StateParams(ui.VisualStateFlagPressed, ui.SpriteParams{Image: panelImage}),
		))
	})

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 20, Height: 10})
	// It is fitted in its own shape, not in that of the picture it is measured by.
	expectSprites(t, h, canvas.Sprite{Image: wideSheet, Frame: 1, Tint: blue, Size: m.Vec2{X: 10, Y: 10}, Transform: m.Translation2x3(10, 5)})
}
