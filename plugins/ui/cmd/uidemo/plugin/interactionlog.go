package plugin

import (
	"fmt"

	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// interactionNames are the names of the kinds of interactions.
var interactionNames = map[ui.InteractionKind]string{
	ui.InteractionDown:        "down",
	ui.InteractionUp:          "up",
	ui.InteractionClick:       "click",
	ui.InteractionDoubleClick: "double click",
	ui.InteractionDragStart:   "drag start",
	ui.InteractionDrag:        "drag",
	ui.InteractionDragEnd:     "drag end",
	ui.InteractionCancel:      "cancel",
	ui.InteractionFocusIn:     "focus in",
	ui.InteractionFocusOut:    "focus out",
	ui.InteractionDismiss:     "dismiss",
}

// maximumLoggedCount is how many interactions a log keeps.
const maximumLoggedCount = 12

// interactionLog is what the game was told last on a screen.
type interactionLog struct {
	// told are the last interactions, the latest last.
	told           []ui.Interaction[ElementID]
	isPointerTaken bool
}

// note notes what the player did. A drag that goes on is noted once.
func (l *interactionLog) note(interactions ui.Interactions[ElementID]) {
	for _, interaction := range interactions.All() {
		if last := len(l.told) - 1; last >= 0 && interaction.Kind == ui.InteractionDrag &&
			l.told[last].Kind == ui.InteractionDrag && l.told[last].ID == interaction.ID {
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
		text := fmt.Sprintf("%s: %s, button %d, at (%.0f, %.0f)", names[interaction.ID],
			interactionNames[interaction.Kind], interaction.Button, interaction.Position.X, interaction.Position.Y)
		if dropTarget, ok := interaction.DropTarget.Get(); ok {
			text += ", over " + names[dropTarget]
		}
		told.Children(tree.Label(ui.TextParams{Text: text}))
	}
	return told
}
