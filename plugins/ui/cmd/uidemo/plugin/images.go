package plugin

import (
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// dieFrameCount is how many frames pictures/dice.png has, side by side.
const dieFrameCount = 4

// The images screen's images, of the pictures in the plugin's redist/all/res.
var (
	arrowImage = canvas.ImageFromFile("pictures/arrow.png")
	diceImage  = canvas.ImageFromFile("pictures/dice.png", canvas.ImageOptions{Sheet: canvas.Grid{Columns: dieFrameCount}})
	panelImage = canvas.ImageFromFile("pictures/panel.png", canvas.ImageOptions{Slice: panelSlice})
	// hollowImage is the same picture with its centre left empty.
	hollowImage = canvas.ImageFromFile("pictures/panel.png", canvas.ImageOptions{Slice: panelSlice, SliceHollow: true})
	cornerImage = canvas.ImageFromFile("pictures/corner.png")
	acrossImage = canvas.ImageFromFile("pictures/stripes.png", canvas.ImageOptions{Wrap: canvas.WrapX})
	downImage   = canvas.ImageFromFile("pictures/stripes.png", canvas.ImageOptions{Wrap: canvas.WrapY})
	middleImage = canvas.ImageFromFile("pictures/middle.png", canvas.ImageOptions{Wrap: canvas.WrapBoth})
	// framePictures are the corner at each corner, sides that wrap along themselves and
	// a middle that wraps both ways.
	framePictures = ui.Sprite9SliceImages{
		Center:      middleImage,
		Top:         acrossImage,
		Right:       downImage,
		Bottom:      acrossImage,
		Left:        downImage,
		TopLeft:     cornerImage,
		TopRight:    cornerImage,
		BottomRight: cornerImage,
		BottomLeft:  cornerImage,
	}
)

// panelSlice are the insets of the panel picture's corners.
var panelSlice = canvas.Insets{Left: 8, Top: 8, Right: 8, Bottom: 8}

// declareImages declares a screen of pictures: images in a row, fitted, turned, mirrored
// and tinted; the frames of a sheet; nine-slices; tiled nine-slices; and some of each
// painted grey by a material set on the row around them.
func declareImages(tree ui.Tree[ElementID], state *demoState) {
	tree.Add(0, tree.Vertical(
		declareImagesRow(tree),
		declareFramesRow(tree),
		declareNineSlicesRow(tree),
		declareTiledNineSlicesRow(tree),
		declareGreyRow(tree, &state.materials),
	).Fill().Padding(12).GapY(12))
}

// declareFramed declares image padded, over a panel of the size of its whole box.
func declareFramed(tree ui.Tree[ElementID], image ui.Element[ElementID]) ui.Element[ElementID] {
	return tree.Overlay(image.Padding(4)).AlignY(ui.AlignCenter).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}

// declareImagesRow declares the arrow as painted, larger, fitted into squares three ways,
// mirrored, turned and tinted.
func declareImagesRow(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	row := tree.Horizontal().GapX(12)
	for _, params := range []ui.SpriteParams{{}, {Scale: 2}} {
		params.Image = arrowImage
		row.Children(declareFramed(tree, tree.Image(params)))
	}
	for _, fit := range []ui.SpriteFit{ui.SpriteStretch, ui.SpriteContain, ui.SpriteCover} {
		row.Children(declareFramed(tree, tree.Image(ui.SpriteParams{Image: arrowImage, Fit: fit}).Width(88).Height(88)))
	}
	for _, params := range []ui.SpriteParams{{FlipX: true}, {Rotation: 0.4}, {Tint: redColor}} {
		params.Image = arrowImage
		params.Scale = 2
		row.Children(declareFramed(tree, tree.Image(params)))
	}
	return row
}

// declareFramesRow declares each frame of the dice with sharp texels, and the last with
// blended ones too.
func declareFramesRow(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	row := tree.Horizontal().GapX(12)
	for frame := range uint32(dieFrameCount) {
		row.Children(declareFramed(tree, tree.Image(ui.SpriteParams{Image: diceImage, Frame: frame, Scale: 3, Filter: canvas.FilterNearest})))
	}
	row.Children(declareFramed(tree, tree.Image(ui.SpriteParams{Image: diceImage, Frame: dieFrameCount - 1, Scale: 3, Filter: canvas.FilterLinear})))
	return row
}

// declareNineSlicesRow declares the panel at its least, larger, with corners twice as
// large, around padded content and with its centre left empty.
func declareNineSlicesRow(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Horizontal(
		tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}),
		tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}).Width(200).Height(100),
		tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage, Scale: 2}).Width(200).Height(100),
		tree.Vertical(declarePanel(tree, greenColor).Width(100).Height(68)).Padding(16).
			Visual(ui.Sprite9Sliced(ui.Sprite9SlicedParams{Image: panelImage, Tint: yellowColor})),
		tree.Overlay(
			declarePanel(tree, blueColor).Width(60).Height(40).AlignX(ui.AlignCenter).AlignY(ui.AlignCenter),
			tree.Image9Sliced(ui.Sprite9SlicedParams{Image: hollowImage}).Width(120).Height(100),
		),
	).GapX(12)
}

// declareTiledNineSlicesRow declares the frame at its least, larger, with tiles twice as
// large, and with no middle.
func declareTiledNineSlicesRow(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	border := framePictures
	border.Center = canvas.Image{}
	return tree.Horizontal(
		tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: framePictures}),
		tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: framePictures}).Width(200).Height(100),
		tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: framePictures, Scale: 2}).Width(264).Height(100),
		tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: border}).Width(200).Height(100),
	).GapX(12)
}

// declareGreyRow declares pictures and a fill painted grey by the row's material, the
// last of them freed of it.
func declareGreyRow(tree ui.Tree[ElementID], materials *demoMaterials) ui.Element[ElementID] {
	return tree.Horizontal(
		tree.Image(ui.SpriteParams{Image: arrowImage, Scale: 2}),
		tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}).Width(100).Height(64),
		tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: framePictures}).Width(100).Height(64),
		declarePanel(tree, redColor).Width(64).Height(64),
		tree.Image(ui.SpriteParams{Image: arrowImage, Scale: 2}).Material(canvas.Material{}),
	).GapX(12).Material(materials.grey)
}
