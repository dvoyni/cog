package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the scrollbars screen's elements: a block of them for the buttons of its list.
const (
	barredListID ElementID = iota + 1
	barredLogID
	barredPictureID
	disabledBarredListID
	firstBarredButtonID
)

// barredButtonCount is how many buttons its list has, and barredLogLineCount how many lines its log.
const (
	barredButtonCount  = 18
	barredLogLineCount = 500
)

// The thicknesses of the screen's scrollbars, in units.
const (
	barThickness     = 14
	gutterThickness  = 22
	thinBarThickness = 8
)

// barredNames are the names of the scrollbars screen's elements.
var barredNames = makeBarredNames()

// makeBarredNames makes barredNames.
func makeBarredNames() map[ElementID]string {
	names := map[ElementID]string{
		barredListID: "list", barredLogID: "log", barredPictureID: "picture", disabledBarredListID: "disabled list",
	}
	for row := range ElementID(barredButtonCount) {
		names[firstBarredButtonID+row] = fmt.Sprintf("button %d", row+1)
	}
	return names
}

// trackColor is the colour of a scrollbar's track.
var trackColor = m.NewColorSrgb8(40, 46, 58, 255)

// scrollbarsState is what the player did on the scrollbars screen.
type scrollbarsState struct {
	log interactionLog
	// positions are where the areas are, as last laid out.
	positions map[ElementID]m.Vec2
}

// react notes what the player did.
func (s *scrollbarsState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	if s.positions == nil {
		s.positions = make(map[ElementID]m.Vec2)
	}
	for _, id := range [...]ElementID{barredListID, barredLogID, barredPictureID} {
		s.positions[id], _, _ = interactions.ScrollPosition(id)
	}
}

// declareScrollbars declares a screen of scrollbars: in a gutter beside a list of buttons whose
// content may be dragged too, over the edge of a log so long that its thumb is as short as it gets,
// along both edges of a picture, and over a list that is disabled. At the right is what the game was
// told last.
func declareScrollbars(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.scrollbars
	list := tree.Vertical().ID(barredListID).ScrollY().DragScroll().StretchY(1).Padding(8).PaddingRight(gutterThickness+8).GapY(6).
		ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		ScrollbarY(declarePanel(tree, trackColor).Width(gutterThickness).Padding(4), declareThumb(tree))
	for row := range ElementID(barredButtonCount) {
		id := firstBarredButtonID + row
		list.Children(tree.Button(id, tree.Label(ui.TextParams{Text: barredNames[id]})).Padding(8).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}))
	}
	lines := tree.Vertical().ID(barredLogID).ScrollY().StretchY(1).Padding(8).
		Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		ScrollbarY(declarePanel(tree, trackColor).Width(barThickness), declareThumb(tree))
	for line := range barredLogLineCount {
		lines.Children(declarePanel(tree, []m.Color{blueColor, greenColor, yellowColor}[line%3]).Width(150).Height(40).ShrinkX(0))
	}
	disabled := tree.Vertical().ID(disabledBarredListID).ScrollY().Height(140).Padding(8).GapY(6).
		State(ui.VisualStateFlagDisabled, 0).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor})).
		ScrollbarY(declarePanel(tree, trackColor).Width(barThickness), declareThumb(tree))
	for range 10 {
		disabled.Children(declarePanel(tree, blueColor).Height(24))
	}
	declareColumn := func(id ElementID, area ui.Element[ElementID]) ui.Element[ElementID] {
		position := state.positions[id]
		return tree.Vertical(
			area, tree.Label(ui.TextParams{Text: fmt.Sprintf("at (%.1f, %.1f)", position.X, position.Y)}),
		).Width(200).GapY(6).ChildrenAlignmentX(ui.AlignStretch)
	}
	tree.Add(0, tree.Horizontal(
		declareColumn(barredListID, list),
		declareColumn(barredLogID, lines),
		tree.Vertical(
			declareColumn(barredPictureID, tree.Image(ui.SpriteParams{Image: arrowImage, Scale: 32}).ID(barredPictureID).
				ScrollX().ScrollY().Height(200).
				ScrollbarX(declarePanel(tree, trackColor).Height(thinBarThickness), declareThumb(tree).MinWidth(40)).
				ScrollbarY(declarePanel(tree, trackColor).Width(thinBarThickness), declareThumb(tree).MinHeight(40))),
			disabled,
		).GapY(12).ChildrenAlignmentX(ui.AlignStretch),
		tree.Spacer(),
		state.log.declare(tree, barredNames),
	).Fill().Padding(12).GapX(12).ChildrenAlignmentY(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}

// declareThumb declares a scrollbar's thumb, lighter under the pointer and while it is held.
func declareThumb(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return declarePanel(tree, idleColor).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor}).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: hoveredColor}).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}
