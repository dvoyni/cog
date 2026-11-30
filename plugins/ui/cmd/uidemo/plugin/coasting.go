package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the coasting screen's elements: a block of them for the buttons of its list.
const (
	coastingListID ElementID = iota + 1
	coastingStripID
	coastingPictureID
	coastingDraggedID
	firstCoastingButtonID
)

// coastingButtonCount is how many buttons its list has, and coastingDraggedRow and
// coastingStripRow are the buttons above which it has a draggable panel and a strip.
const (
	coastingButtonCount = 40
	coastingDraggedRow  = 2
	coastingStripRow    = 5
)

// coastingNames are the names of the coasting screen's elements.
var coastingNames = makeCoastingNames()

// makeCoastingNames makes coastingNames.
func makeCoastingNames() map[ElementID]string {
	names := map[ElementID]string{
		coastingListID: "list", coastingStripID: "strip", coastingPictureID: "picture", coastingDraggedID: "draggable",
	}
	for row := range ElementID(coastingButtonCount) {
		names[firstCoastingButtonID+row] = fmt.Sprintf("button %d", row+1)
	}
	return names
}

// coastingState is what the player did on the coasting screen.
type coastingState struct {
	log interactionLog
	// position is where the list is, as last laid out.
	position m.Vec2
}

// react notes what the player did.
func (s *coastingState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	s.position, _, _ = interactions.ScrollPosition(coastingListID)
}

// declareCoasting declares a screen of content that is dragged and coasts: a list of buttons, with
// a draggable panel and a strip that scrolls sideways in it, and a picture that scrolls both ways.
// At the right is what the game was told last.
func declareCoasting(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.coasting
	list := tree.Vertical().ID(coastingListID).ScrollY().DragScroll().StretchY(1).Padding(8).GapY(6).
		ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for row := range ElementID(coastingButtonCount) {
		switch row {
		case coastingDraggedRow:
			list.Children(tree.Horizontal(tree.Label(ui.TextParams{Text: "draggable"})).ID(coastingDraggedID).
				Draggable().Cursor(ui.CursorShapeMove).Padding(8).Visual(ui.Color(ui.ColorParams{Color: redColor})))
		case coastingStripRow:
			list.Children(declareStrip(tree, coastingStripID).DragScroll())
		}
		id := firstCoastingButtonID + row
		list.Children(tree.Button(id, tree.Label(ui.TextParams{Text: coastingNames[id]})).Padding(8).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}))
	}
	tree.Add(0, tree.Horizontal(
		tree.Vertical(
			list,
			tree.Label(ui.TextParams{Text: fmt.Sprintf("at %.1f", state.position.Y)}),
		).Width(220).HeightRel(1).GapY(6).ChildrenAlignmentX(ui.AlignStretch),
		tree.Image(ui.SpriteParams{Image: arrowImage, Scale: 32}).ID(coastingPictureID).ScrollX().ScrollY().DragScroll().
			Width(260).Height(260),
		tree.Spacer(),
		state.log.declare(tree, coastingNames),
	).Fill().Padding(12).GapX(12).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})))
}
