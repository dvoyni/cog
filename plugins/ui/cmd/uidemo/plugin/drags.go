package plugin

import (
	"fmt"
	"slices"
	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/ui"
)

// The IDs of the drags screen's elements: a block of them for the slots, and one for the
// items.
const (
	sliderID ElementID = iota + 1
	fuseID
	firstItemID
	firstSlotID = firstItemID + dragItemCount
	touchID     = firstSlotID + dragSlotCount
)

// dragItemCount and dragSlotCount are how many items and slots the drags screen has. The
// last slot is disabled.
const (
	dragItemCount = 3
	dragSlotCount = 6
)

// dragItemColors are the items' colours.
var dragItemColors = [dragItemCount]m.Color{redColor, greenColor, yellowColor}

// fuseUpdateCount is how many updates the fuse is held before it is disabled, and for how
// many it is then.
const fuseUpdateCount = 60

// touchLongPressTime and touchDragThreshold are what a long press takes and how far a drag
// starts from its press while the drags screen is played as by touch: a finger is held still
// to ask what something is, and moves more than a mouse does as it taps.
const (
	touchLongPressTime         = 400 * time.Millisecond
	touchDragThreshold float32 = 12
)

// dragNames are the names of the drags screen's elements.
var dragNames = makeDragNames()

// makeDragNames makes dragNames.
func makeDragNames() map[ElementID]string {
	names := map[ElementID]string{sliderID: "slider", fuseID: "fuse", touchID: "touch"}
	for item, name := range [dragItemCount]string{"red", "green", "yellow"} {
		names[firstItemID+ElementID(item)] = name
	}
	for slot := range dragSlotCount {
		names[firstSlotID+ElementID(slot)] = fmt.Sprintf("slot %d", slot+1)
	}
	return names
}

// dragsState is what the player did on the drags screen.
type dragsState struct {
	log interactionLog
	// itemSlots is the slot each item lies in.
	itemSlots [dragItemCount]int
	// dragged is the item dragged, and draggedRect where it is drawn.
	dragged     m.Maybe[int]
	draggedRect m.Rect
	// sliderShare is how far along its track the slider is set.
	sliderShare float32
	// isFuseHeld is whether the fuse is, heldUpdateCount for how many updates it has been,
	// and disabledUpdateCount for how many it is yet to be disabled.
	isFuseHeld          bool
	heldUpdateCount     int
	disabledUpdateCount int
	// isTouch is whether the screen is played as by touch, which react has ui read the
	// pointer's presses as.
	isTouch bool
}

// makeDragsState answers the screen as it is at first, each item in a slot of its own.
func makeDragsState() dragsState {
	return dragsState{itemSlots: [dragItemCount]int{0, 1, 2}}
}

// moveItem moves item into slot, what lies there taking its place.
func (s *dragsState) moveItem(item, slot int) {
	if other := slices.Index(s.itemSlots[:], slot); other >= 0 {
		s.itemSlots[other] = s.itemSlots[item]
	}
	s.itemSlots[item] = slot
}

// react does what the player did: it drags items onto slots, puts an item clicked twice
// back, sets the slider, burns the fuse and switches touch on and off.
func (s *dragsState) react(interactions ui.Interactions[ElementID]) {
	s.log.note(interactions, false)
	s.disabledUpdateCount = max(s.disabledUpdateCount-1, 0)
	if s.isFuseHeld {
		s.heldUpdateCount++
	} else {
		s.heldUpdateCount = 0
	}
	if s.heldUpdateCount == fuseUpdateCount {
		s.disabledUpdateCount = fuseUpdateCount
	}
	for _, interaction := range interactions.All() {
		switch {
		case interaction.Button != ui.ButtonLeft:
		case interaction.ID == sliderID:
			s.reactToSlider(interaction)
		case interaction.ID == fuseID:
			s.isFuseHeld = interaction.Kind == ui.InteractionDown
		case interaction.ID == touchID && interaction.Kind == ui.InteractionClick:
			s.isTouch = !s.isTouch
		case interaction.ID >= firstItemID && interaction.ID < firstSlotID:
			s.reactToItem(int(interaction.ID-firstItemID), interaction)
		}
	}
}

// reactToSlider sets the slider where it is pressed or dragged to.
func (s *dragsState) reactToSlider(interaction ui.Interaction[ElementID]) {
	switch interaction.Kind {
	case ui.InteractionDown, ui.InteractionDrag, ui.InteractionDragEnd:
		s.sliderShare = m.Clamp01((interaction.Position.X - interaction.Rect.X) / interaction.Rect.Width)
	}
}

// reactToItem drags item, drops it, or puts it back.
func (s *dragsState) reactToItem(item int, interaction ui.Interaction[ElementID]) {
	switch interaction.Kind {
	case ui.InteractionDrag:
		s.dragged = m.Some(item)
		s.draggedRect = interaction.Rect.Translate(interaction.Movement)
	case ui.InteractionDragEnd:
		s.dragged = m.Maybe[int]{}
		slot, ok := interaction.DropTarget.Get()
		if ok && slot >= firstSlotID && slot < firstSlotID+dragSlotCount-1 {
			s.moveItem(item, int(slot-firstSlotID))
		}
	case ui.InteractionCancel:
		s.dragged = m.Maybe[int]{}
	case ui.InteractionDoubleClick:
		s.moveItem(item, item)
	}
}

// declareDrags declares a screen of items dragged between slots, a slider, a fuse that is
// disabled while it is held, a switch that has the screen played as by touch and panels that
// give the pointer a shape, at the left, and what the game was told last at the right.
func declareDrags(tree ui.Tree[ElementID], demo *demoState) {
	state := &demo.drags
	slots := tree.Grid().Columns(3).GapX(8).GapY(8)
	for slot := range dragSlotCount {
		declared := tree.Overlay().ID(firstSlotID+ElementID(slot)).Width(96).Height(64).Padding(8).
			ChildrenAlignmentX(ui.AlignStretch).ChildrenAlignmentY(ui.AlignStretch).
			Visual(ui.Color(ui.ColorParams{Color: blueColor})).
			StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
		if slot == dragSlotCount-1 {
			declared.State(ui.VisualStateFlagDisabled, 0).Cursor(ui.CursorShapeNotAllowed)
		}
		for item := range dragItemCount {
			if state.itemSlots[item] == slot && state.dragged != m.Some(item) {
				declared.Children(declareDragItem(tree, item))
			}
		}
		slots.Children(declared)
	}
	controls := tree.Vertical(
		slots,
		declareSlider(tree, state),
		declareFuse(tree, state),
		declareTouch(tree, state),
		declareCursorPanels(tree),
	).Padding(8).GapY(16).ChildrenAlignmentX(ui.AlignStretch).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	tree.Add(0, declarePanel(tree, backgroundColor).Fill().IgnoreHitTest())
	tree.Add(0, tree.Horizontal(controls, tree.Spacer().IgnoreHitTest(), state.log.declare(tree, dragNames)).Fill().Padding(12).IgnoreHitTest())
	if item, ok := state.dragged.Get(); ok {
		rect := state.draggedRect
		// It is under the pointer, so it lets the pointer through to the slot beneath.
		tree.Add(1, declareDragItem(tree, item).Left(rect.X).Top(rect.Y).Width(rect.Width).Height(rect.Height).IgnoreHitTest())
	}
}

// declareDragItem declares an item.
func declareDragItem(tree ui.Tree[ElementID], item int) ui.Element[ElementID] {
	return declarePanel(tree, dragItemColors[item]).ID(firstItemID + ElementID(item)).Draggable().Cursor(ui.CursorShapeMove)
}

// declareSlider declares the slider, its whole track one draggable element.
func declareSlider(tree ui.Tree[ElementID], state *dragsState) ui.Element[ElementID] {
	return tree.Overlay(
		declarePanel(tree, greenColor).WidthRel(state.sliderShare).HeightRel(1),
		tree.Label(ui.TextParams{Text: fmt.Sprintf("slider: %.0f%%", 100*state.sliderShare)}).AlignY(ui.AlignCenter).Left(8),
	).ID(sliderID).Height(32).Draggable().Cursor(ui.CursorShapeResizeEastWest).
		Visual(ui.Color(ui.ColorParams{Color: backgroundColor}))
}

// declareFuse declares the fuse, disabled once it was held for a while.
func declareFuse(tree ui.Tree[ElementID], state *dragsState) ui.Element[ElementID] {
	fuse := tree.Button(fuseID, tree.Label(ui.TextParams{Text: "fuse: hold for a second"})).Height(32).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor}).
		StateParams(ui.VisualStateFlagDisabled, ui.ColorParams{Color: disabledColor})
	if state.disabledUpdateCount > 0 {
		fuse.State(ui.VisualStateFlagDisabled, 0)
	}
	return fuse
}

// declareTouch declares the switch that has the screen played as by touch, saying whether it
// is.
func declareTouch(tree ui.Tree[ElementID], state *dragsState) ui.Element[ElementID] {
	text := "touch: off"
	if state.isTouch {
		text = "touch: on, hold still for a long press"
	}
	return tree.Button(touchID, tree.Label(ui.TextParams{Text: text})).Height(32).
		Visual(ui.Color(ui.ColorParams{Color: blueColor})).
		StateParams(ui.VisualStateFlagPressed, ui.ColorParams{Color: pressedColor})
}

// declareCursorPanels declares panels of which one gives the pointer a shape, one inside it
// another, and one none.
func declareCursorPanels(tree ui.Tree[ElementID]) ui.Element[ElementID] {
	return tree.Horizontal(
		tree.Overlay(
			tree.Label(ui.TextParams{Text: "text"}),
			tree.Overlay(tree.Label(ui.TextParams{Text: "cross"})).Right(0).Top(0).Bottom(0).Width(60).
				Cursor(ui.CursorShapeCrosshair).Visual(ui.Color(ui.ColorParams{Color: redColor})),
		).StretchX(1).Height(48).Cursor(ui.CursorShapeText).Visual(ui.Color(ui.ColorParams{Color: backgroundColor})),
		tree.Overlay(tree.Label(ui.TextParams{Text: "none"})).StretchX(1).Height(48).
			Visual(ui.Color(ui.ColorParams{Color: backgroundColor})),
	).GapX(8)
}
