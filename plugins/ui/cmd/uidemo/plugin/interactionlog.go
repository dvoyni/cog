package plugin

import (
	"fmt"
	"strconv"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// interactionNames are the names of the kinds of interactions.
var interactionNames = map[ui.InteractionKind]string{
	ui.InteractionDown:        "down",
	ui.InteractionUp:          "up",
	ui.InteractionClick:       "click",
	ui.InteractionDoubleClick: "double click",
	ui.InteractionLongPress:   "long press",
	ui.InteractionDragStart:   "drag start",
	ui.InteractionDrag:        "drag",
	ui.InteractionDragEnd:     "drag end",
	ui.InteractionCancel:      "cancel",
	ui.InteractionIn:          "in",
	ui.InteractionHover:       "hover",
	ui.InteractionOut:         "out",
	ui.InteractionFocusIn:     "focus in",
	ui.InteractionFocusOut:    "focus out",
	ui.InteractionDismiss:     "dismiss",
	ui.InteractionEditStart:   "edit start",
	ui.InteractionEdit:        "edit",
	ui.InteractionSubmit:      "submit",
	ui.InteractionEditEnd:     "edit end",
	ui.InteractionAdjust:      "adjust",
}

// partNames are the names of the parts of an element, after its own.
var partNames = map[ui.Part]string{
	ui.PartScrollbarXTrack: "'s x track",
	ui.PartScrollbarXThumb: "'s x thumb",
	ui.PartScrollbarYTrack: "'s y track",
	ui.PartScrollbarYThumb: "'s y thumb",
}

// directionNames are the names of the directions.
var directionNames = map[ui.NavigationAction]string{
	ui.NavigationUp:    "up",
	ui.NavigationDown:  "down",
	ui.NavigationLeft:  "left",
	ui.NavigationRight: "right",
}

// maximumLoggedCount is how many interactions a log keeps.
const maximumLoggedCount = 12

// interactionLog is what the game was told last on a screen.
type interactionLog struct {
	// told are the last interactions, the latest last.
	told           []ui.Interaction[ElementID]
	isPointerTaken bool
}

// note notes what the player did, hovering too where notesHovering says so. A drag or a
// hover that goes on is noted once.
func (l *interactionLog) note(interactions ui.Interactions[ElementID], notesHovering bool) {
	for _, interaction := range interactions.All() {
		isHovering := interaction.Kind == ui.InteractionIn || interaction.Kind == ui.InteractionHover || interaction.Kind == ui.InteractionOut
		if isHovering && !notesHovering {
			continue
		}
		goesOn := interaction.Kind == ui.InteractionDrag || interaction.Kind == ui.InteractionHover
		if last := len(l.told) - 1; goesOn && last >= 0 &&
			l.told[last].Kind == interaction.Kind && l.told[last].ID == interaction.ID && l.told[last].Part == interaction.Part {
			l.told[last] = interaction
			continue
		}
		l.told = append(l.told, interaction)
	}
	l.told = l.told[max(len(l.told)-maximumLoggedCount, 0):]
	l.isPointerTaken = interactions.IsPointerTaken(platform.Window{})
}

// declare declares a box of what was told, the elements called by names, and whether the
// interface has the pointer.
func (l *interactionLog) declare(tree ui.Tree[ElementID], names map[ElementID]string) ui.Element[ElementID] {
	told := tree.Vertical(
		tree.Label(ui.TextParams{Text: fmt.Sprintf("the pointer is the interface's: %v", l.isPointerTaken)}),
	).Width(340).Padding(8).GapY(4).Visual(ui.Color(ui.ColorParams{Color: frameColor}))
	for _, interaction := range l.told {
		text := fmt.Sprintf("%s%s: %s, button %d, at (%.0f, %.0f)", names[interaction.ID], partNames[interaction.Part],
			interactionNames[interaction.Kind], interaction.Button, interaction.Position.X, interaction.Position.Y)
		if dropTarget, ok := interaction.DropTarget.Get(); ok {
			text += ", over " + names[dropTarget]
		}
		if interaction.Text != "" {
			text += ", " + strconv.Quote(interaction.Text)
		}
		if interaction.Kind == ui.InteractionAdjust {
			text += ", " + directionNames[interaction.Direction]
		}
		told.Children(tree.Label(ui.TextParams{Text: text}))
	}
	return told
}
