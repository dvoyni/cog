package plugin

import (
	"fmt"
	"math"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// firstScrollingButtonID is the ID of the first of the scrolling screen's buttons, apart from the
// buttons screen's.
const firstScrollingButtonID ElementID = 100

// The IDs of its scroll areas.
const (
	listAreaID ElementID = iota + 200
	stripAreaID
	textAreaID
	pictureAreaID
	pageAreaID
	nestedAreaID
	pageStripAreaID
)

// Two of the areas hold rows, whose IDs are these and the rows' numbers.
const (
	listRowID   ElementID = 300
	nestedRowID ElementID = 1000
)

// scrollingButtons are the scrolling screen's buttons, from firstScrollingButtonID up, with what
// each asks for as the screen is declared.
var scrollingButtons = [...]struct {
	name   string
	answer func(state *scrollingState, tree ui.Tree[ElementID])
}{
	{"list: start", func(_ *scrollingState, tree ui.Tree[ElementID]) { tree.ScrollTo(listAreaID, m.Vec2{}) }},
	{"list: end", func(_ *scrollingState, tree ui.Tree[ElementID]) { tree.ScrollTo(listAreaID, scrollingEnd) }},
	{"list: show row 15", func(_ *scrollingState, tree ui.Tree[ElementID]) { tree.ScrollIntoView(listRowID + shownRow) }},
	{"list: add a row", func(state *scrollingState, tree ui.Tree[ElementID]) {
		state.addedRowCount++
		tree.ScrollIntoView(listRowID + ElementID(startRowCount+state.addedRowCount))
	}},
	{"list: disable", func(state *scrollingState, _ ui.Tree[ElementID]) { state.isDisabled = !state.isDisabled }},
	{"list: hide", func(state *scrollingState, _ ui.Tree[ElementID]) { state.isHidden = !state.isHidden }},
	{"strip: end", func(_ *scrollingState, tree ui.Tree[ElementID]) { tree.ScrollTo(stripAreaID, scrollingEnd) }},
	{"text: end", func(_ *scrollingState, tree ui.Tree[ElementID]) { tree.ScrollTo(textAreaID, scrollingEnd) }},
	{"picture: middle", func(_ *scrollingState, tree ui.Tree[ElementID]) {
		tree.ScrollTo(pictureAreaID, m.Vec2{X: 92, Y: 68})
	}},
	{"page: show nested row 8", func(_ *scrollingState, tree ui.Tree[ElementID]) {
		tree.ScrollIntoView(nestedRowID + shownNestedRow)
	}},
}

// scrollingEnd is past the end of every area's content, and so stands for it.
var scrollingEnd = m.Vec2{X: math.MaxFloat32, Y: math.MaxFloat32}

// The scrolling screen's rows: how many its list starts with, the one shown by a button, and
// the same for the list nested in its page.
const (
	startRowCount  = 20
	shownRow       = 15
	nestedRowCount = 12
	shownNestedRow = 8
)

// scrollingText is a text taller than the box it is in.
const scrollingText = "A label scrolls as any element does. Its text is moved through its box, and cut to all of it, " +
	"padding and all, while the panel behind stays where it is.\n\nWhat is shown here is a box " +
	"as tall as a few lines, and the rest of them are below."

// scrollingState is what the player did on the scrolling screen.
type scrollingState struct {
	// addedRowCount is how many rows were added to the list.
	addedRowCount int
	isDisabled    bool
	isHidden      bool
	// clicked are the buttons clicked since the screen was last declared, by where they lie
	// among scrollingButtons.
	clicked []int
	// position and furthest are where the list is and how far it can go, as last laid out.
	position m.Vec2
	furthest m.Vec2
}

// react notes what the player did.
func (s *scrollingState) react(interactions ui.Interactions[ElementID]) {
	for index := range scrollingButtons {
		if interactions.Clicked(firstScrollingButtonID + ElementID(index)) {
			s.clicked = append(s.clicked, index)
		}
	}
	s.position, s.furthest, _ = interactions.ScrollPosition(listAreaID)
}

// declareScrolling declares a screen of scroll areas, moved by the buttons at its left, the
// wheel and a touchpad: a list between a header and a footer it gives its room to, a strip of
// panels that scrolls sideways, a text, a picture that scrolls both ways, and a page with a
// list and a strip in it.
func declareScrolling(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.scrolling
	for _, index := range state.clicked {
		scrollingButtons[index].answer(state, tree)
	}
	state.clicked = state.clicked[:0]

	buttons := tree.Vertical().GapY(6).ChildrenAlignmentX(ui.AlignStretch)
	for index := range scrollingButtons {
		label := tree.Label(ui.TextParams{Text: scrollingButtons[index].name})
		buttons.Children(tree.Button(firstScrollingButtonID+ElementID(index), label).Padding(6, 8).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}))
	}
	tree.Add(0, tree.Horizontal(
		buttons,
		declareScrollingList(tree, state),
		tree.Vertical(
			declareStrip(tree, stripAreaID),
			declareScrollingText(tree),
			tree.Image(ui.SpriteParams{Image: arrowImage, Scale: 8}).ID(pictureAreaID).ScrollX().ScrollY().Width(200).Height(120),
		).Width(280).GapY(12).ChildrenAlignmentX(ui.AlignStretch),
		declarePage(tree),
	).Fill().Padding(12).GapX(12).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareScrollingList declares a column of a set height: a header, the list and a footer.
func declareScrollingList(tree ui.Tree[ElementID], state *scrollingState) ui.Element[ElementID] {
	list := tree.Vertical().ID(listAreaID).ScrollY().Padding(8).GapY(4).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for row := range ElementID(startRowCount + state.addedRowCount) {
		list.Children(declareScrollingRow(tree, listRowID+1+row, int(row)+1))
	}
	if state.isDisabled {
		list.State(ui.VisualStateFlagDisabled, 0)
	}
	if state.isHidden {
		list = ui.Element[ElementID]{}
	}
	return tree.Vertical(
		tree.Label(ui.TextParams{Text: "a header"}),
		list,
		tree.Label(ui.TextParams{Text: fmt.Sprintf("at %.1f of %.1f", state.position.Y, state.furthest.Y)}),
	).Width(200).Height(420).GapY(6).ChildrenAlignmentX(ui.AlignStretch)
}

// declareScrollingRow declares the row numbered number, with id.
func declareScrollingRow(tree ui.Tree[ElementID], id ElementID, number int) ui.Element[ElementID] {
	return tree.Horizontal(tree.Label(ui.TextParams{Text: fmt.Sprintf("row %d", number)})).ID(id).Padding(4).
		Visual(ui.Color(ui.ColorParams{Color: idleColor})).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
}

// declareStrip declares a strip of panels, with id, that scrolls sideways.
func declareStrip(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	strip := tree.Horizontal().ID(id).ScrollX().Padding(6).GapX(6).
		Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for index := range 12 {
		color := blueColor
		if index%2 == 1 {
			color = yellowColor
		}
		strip.Children(declarePanel(tree, color).Width(50).Height(50))
	}
	return strip
}

// declareScrollingText declares a text that scrolls, over a panel that does not.
func declareScrollingText(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Overlay(
		tree.Label(ui.TextParams{Text: scrollingText, WordWrapping: true}).ID(textAreaID).ScrollY().Padding(10).WidthRel(1).HeightRel(1),
	).Height(96).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}

// declarePage declares a page that scrolls, with a list that scrolls in the middle of it and a
// strip that scrolls sideways below that.
func declarePage(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	nested := tree.Vertical().ID(nestedAreaID).ScrollY().MaxHeight(110).Padding(6).GapY(4).ShrinkY(0).
		ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: backgroundColor}))
	for row := range ElementID(nestedRowCount) {
		nested.Children(declareScrollingRow(tree, nestedRowID+1+row, int(row)+1))
	}
	return tree.Vertical(
		declarePanel(tree, redColor).Height(200),
		nested,
		declareStrip(tree, pageStripAreaID),
		declarePanel(tree, greenColor).Height(200),
	).ID(pageAreaID).ScrollY().Width(180).Height(260).Padding(8).GapY(8).ChildrenAlignmentX(ui.AlignStretch).
		Visual(ui.Color(ui.ColorParams{Color: frameColor}))
}
