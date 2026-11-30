package plugin

import "github.com/dvoyni/cog/plugins/ui"

// The IDs of the hovers screen's elements.
const (
	badgedCardID ElementID = iota + 1
	outerCardID
	innerCardID
	shyCardID
	slidingCardID
)

// hoverNames are the names of the hovers screen's elements.
var hoverNames = map[ElementID]string{
	badgedCardID:  "badged",
	outerCardID:   "outer",
	innerCardID:   "inner",
	shyCardID:     "shy: hover for a second",
	slidingCardID: "sliding",
}

// shyUpdateCount is how many updates the shy card is hovered before it is disabled, and for
// how many it is then.
const shyUpdateCount = 60

// slideLength is how far the sliding card slides, a unit an update, and back.
const slideLength = 220

// hoversState is what the player did on the hovers screen.
type hoversState struct {
	log interactionLog
	// hoveredUpdateCount is for how many updates the shy card has been hovered, and
	// disabledUpdateCount for how many it is yet to be disabled.
	hoveredUpdateCount  int
	disabledUpdateCount int
	// updateCount is how many updates the screen has been shown for.
	updateCount int
}

// react notes what the player did.
func (s *hoversState) react(interactions ui.Interactions[ElementID]) {
	s.updateCount++
	s.disabledUpdateCount = max(s.disabledUpdateCount-1, 0)
	if _, isHovered := interactions.Has(shyCardID, ui.InteractionHover, ui.ButtonNone); isHovered {
		s.hoveredUpdateCount++
	} else {
		s.hoveredUpdateCount = 0
	}
	if s.hoveredUpdateCount == shyUpdateCount {
		s.disabledUpdateCount = shyUpdateCount
	}
	s.log.note(interactions, true)
}

// declareHovers declares a screen of cards at the left, each turquoise while the
// pointer is over it, and at the right what the game was told last: one with a badge hung on its
// corner, one inside another, one that is disabled once it has been hovered for a while, and
// one that slides to and fro, under a pointer that stays too.
func declareHovers(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.hovers
	// The pointer on the badge is on the card, whose states the badge takes none of.
	badge := declarePanel(tree, yellowColor).Width(24).Height(24).Right(-8).Top(-8).Layer(1)
	outer := declareHoverCard(tree, outerCardID)
	outer.Children(declareHoverCard(tree, innerCardID).Visual(ui.Color(ui.ColorParams{Color: greenColor})).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: yellowColor}))
	shy := declareHoverCard(tree, shyCardID)
	if state.disabledUpdateCount > 0 {
		shy.State(ui.VisualStateFlagDisabled, 0)
	}
	slide := state.updateCount % (2 * slideLength)
	cards := tree.Vertical(
		ui.WithFloating(declareHoverCard(tree, badgedCardID), badge),
		outer,
		shy,
		tree.Overlay(declareHoverCard(tree, slidingCardID).Width(104).Left(float32(min(slide, 2*slideLength-slide)))).Width(324),
	).Width(340).Padding(8).GapY(16).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	tree.Add(0, declarePanel(tree, backgroundColor).Fill().IgnoreHitTest())
	tree.Add(0, tree.Horizontal(cards, tree.Spacer().IgnoreHitTest(), state.log.declare(tree, hoverNames)).Fill().Padding(12).IgnoreHitTest())
}

// declareHoverCard declares the card with id, which says its name.
func declareHoverCard(tree ui.Tree[ElementID], id ElementID) ui.Element[ElementID] {
	return tree.Button(id, tree.Label(ui.TextParams{Text: hoverNames[id]})).Padding(12).GapY(8).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagHovered, ui.ColorParams{Color: hoveredColor}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
}
