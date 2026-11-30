package plugin

import "github.com/dvoyni/cog/plugins/ui"

// inspectionScreenName names the screen that shows its own inspection, which a task
// declares in a tree of its own.
const inspectionScreenName = "inspection"

// inspectedText is the inspection screen's tree, as its last inspection wrote it. It is a
// private resource.
type inspectedText struct {
	text string
}

// declareInspected declares the part of the inspection screen that is inspected: at the
// left a box as wide as a third of the window, with a label that wraps and a row of two
// panels apart.
func declareInspected(tree ui.Tree[ElementID], _ *demoMaterials) {
	tree.Add(0, tree.Overlay(
		tree.Vertical(
			tree.Label(ui.TextParams{Text: "The text beside this box says what layout made of it.", WordWrapping: true}),
			tree.Horizontal(
				declarePanel(tree, redColor).Width(40).Height(24),
				tree.Spacer(),
				declarePanel(tree, greenColor).Width(60).Height(24),
			),
		).ID(1).WidthRel(0.33).Padding(8).GapY(8).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor})),
	).Fill().Padding(12).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareInspectedText declares text at the right of the inspection screen.
func declareInspectedText(tree ui.Tree[ElementID], text string) {
	tree.Add(0, tree.Overlay(
		tree.Label(ui.TextParams{Text: text, Size: 11, WordWrapping: true}).LeftRel(0.35).Right(0).Top(0),
	).Fill().Padding(12))
}
