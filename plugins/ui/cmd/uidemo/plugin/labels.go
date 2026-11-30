package plugin

import (
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// paragraph is a text long enough to wrap anywhere on the labels screen.
const paragraph = "This paragraph wraps at whatever width it is given. Make the window narrower and it takes more lines, pushing down what lies below it, and never splits a word that fits a line."

// The labels screen's parts of a text in colours of their own, kept so that a frame makes
// none.
var labelSpans = []canvas.Span{
	{Text: "Spans: a "}, {Text: "red", Tint: redColor}, {Text: " word and a "}, {Text: "blue", Tint: blueColor}, {Text: " one"},
}

// declareLabels declares a screen of labels: at the left a list capped at 300, one label
// in each of its ways of being drawn under it, and at the right a paragraph as wide as the
// room left, with boxes that show where text is aligned in them.
func declareLabels(tree ui.Tree[ElementID], _ *demoMaterials, _ *buttonsState) {
	tree.Add(0, tree.Horizontal(
		tree.Vertical(declareLabelsList(tree), declareLabelsStyles(tree)).GapY(12).ChildrenAlignmentX(ui.AlignStretch),
		tree.Vertical(
			tree.Label(ui.TextParams{Text: paragraph, WordWrapping: true, Color: yellowColor}),
			declareLabelsAlignments(tree),
			declareLabelsBaselines(tree),
		).GapY(12).StretchX(1).ChildrenAlignmentX(ui.AlignStretch),
	).Fill().Padding(12).GapX(12).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareLabelsList declares a list as wide as its longest item, up to 300, where that one
// wraps and its row grows.
func declareLabelsList(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	list := tree.Vertical().MaxWidth(300).Padding(8).GapY(6).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for _, text := range [...]string{"Sword", "Healing potion", "A map of the northern marshes, torn along one edge"} {
		list.Children(tree.Horizontal(
			declarePanel(tree, yellowColor).Width(16).Height(16),
			tree.Label(ui.TextParams{Text: text, WordWrapping: true}),
		).Padding(4).GapX(8).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
	}
	return list
}

// declareLabelsStyles declares a label for each way of drawing one.
func declareLabelsStyles(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Vertical(
		tree.Label(ui.TextParams{Text: `Markup: \c:#e8be48{yellow \c:#d64840{red} yellow}`, Markup: true}),
		tree.Label(ui.TextParams{Spans: labelSpans}),
		tree.Label(ui.TextParams{Text: "Outlined", Size: 32, Profile: canvas.Outline(4, redColor)}),
		tree.Label(ui.TextParams{Text: "Shadowed", Size: 32, Profile: canvas.DropShadow(m.Vec2{X: 3, Y: 3}, 1, m.Black)}),
		tree.Label(ui.TextParams{Text: "Letters apart", Tracking: 0.3}),
		tree.Label(ui.TextParams{Text: "Lines\napart", LineHeight: 2, Color: greenColor}),
	).Padding(8).GapY(6).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}

// declareLabelsAlignments declares a box for each alignment, and one narrower than its text,
// which does not wrap and is cut by its box.
func declareLabelsAlignments(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	box := func(params ui.TextParams) ui.Element[ElementID] {
		return tree.Overlay(tree.Label(params).Fill()).Height(40).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	}
	return tree.Vertical(
		box(ui.TextParams{Text: "start"}),
		box(ui.TextParams{Text: "centre", Alignment: canvas.TextAlignCenter}),
		box(ui.TextParams{Text: "end", Alignment: canvas.TextAlignEnd}),
		// The mark it starts with makes it a right-to-left paragraph.
		box(ui.TextParams{Text: "‏the start, right to left"}),
		box(ui.TextParams{Text: "a line cut by its box"}).Width(100).AlignX(ui.AlignStart),
	).GapY(6).ChildrenAlignmentX(ui.AlignStretch)
}

// declareLabelsBaselines declares labels of several sizes on one baseline.
func declareLabelsBaselines(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Horizontal(
		tree.Label(ui.TextParams{Text: "Large", Size: 48}),
		tree.Label(ui.TextParams{Text: "middling", Size: 24}),
		tree.Label(ui.TextParams{Text: "small", Size: 12}),
	).GapX(8).Padding(8).ChildrenAlignmentY(ui.AlignBaseline).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}
