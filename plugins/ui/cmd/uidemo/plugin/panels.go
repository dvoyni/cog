package plugin

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The colours of the panels screen, of which others take some.
var (
	backgroundColor = m.NewColorSrgb8(28, 32, 40, 255)
	frameColor      = m.NewColorSrgb8(52, 60, 74, 255)
	redColor        = m.NewColorSrgb8(214, 72, 64, 255)
	greenColor      = m.NewColorSrgb8(86, 178, 92, 255)
	blueColor       = m.NewColorSrgb8(72, 122, 220, 255)
	yellowColor     = m.NewColorSrgb8(232, 190, 72, 255)
)

// declarePanels declares a screen of colour panels alone, with no camera of its own: a
// header whose parts stretch, with a badge floating over its corner, and under it a
// list at the left, a grid in the middle and a box at the right that cuts what sticks
// out of it.
func declarePanels(tree ui.Tree[ElementID], _ *demoMaterials, _ *buttonsState) {
	tree.Add(0, tree.Vertical(
		declarePanelsHeader(tree),
		tree.Horizontal(
			declarePanelsList(tree),
			declarePanelsGrid(tree),
			declarePanelsBox(tree),
		).GapX(12).StretchY(1).ChildrenAlignmentY(ui.AlignStretch),
	).Fill().Padding(12).GapY(12).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declarePanel declares a panel of color.
func declarePanel(tree ui.Tree[ElementID], color m.Color) ui.Element[ElementID] {
	return tree.ColorPanel(ui.ColorParams{Color: color})
}

// declarePanelsHeader declares three panels that share a row one to two to one, and a
// badge floating over the last one's corner.
func declarePanelsHeader(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	badge := declarePanel(tree, yellowColor).Width(24).Height(24).Right(-8).Top(-8).Layer(1)
	return tree.Horizontal(
		declarePanel(tree, redColor).StretchX(1),
		declarePanel(tree, greenColor).StretchX(2),
		ui.WithFloating(declarePanel(tree, blueColor).StretchX(1), badge),
	).Height(64).Padding(12).GapX(8).ChildrenAlignmentY(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}

// declarePanelsList declares rows as wide as the widest of them asks for.
func declarePanelsList(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	list := tree.Vertical().Padding(8).GapY(6).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for row := range 8 {
		list.Children(tree.Horizontal(
			declarePanel(tree, yellowColor).Width(16).Height(16),
			tree.Spacer(),
			declarePanel(tree, greenColor).Width(float32(20+20*row)).Height(16),
		).Padding(4).GapX(8).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
	}
	return list
}

// declarePanelsGrid declares a grid of three columns in the width left over.
func declarePanelsGrid(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	grid := tree.Grid().Columns(3).StretchX(1).Padding(8).GapX(8).GapY(8).
		ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for cell := range 9 {
		color := blueColor
		if cell%2 == 1 {
			color = redColor
		}
		grid.Children(declarePanel(tree, color).MinWidth(40).MinHeight(40))
	}
	return grid
}

// declarePanelsBox declares a box with a panel sticking out of its corner, and one with
// no colour in its middle.
func declarePanelsBox(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Overlay(
		declarePanel(tree, redColor).Width(120).Height(120).Right(-60).Bottom(-60),
		tree.ColorPanel(ui.ColorParams{}).Width(40).Height(40).AlignX(ui.AlignCenter).AlignY(ui.AlignCenter),
	).Width(160).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}
