package ui

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// Inspection is one frame written down in ui's terms: the trees it drew, what each
// element was declared as and what layout made of it, and beside them canvas's own
// inspection of the same frame, which holds render's. Inspector.ReadInspection answers
// the one RequestInspection asked for, and String writes it as text, for an agent to
// log. It is a copy, which later updates leave as it is.
type Inspection[ID comparable] struct {
	// Beat is the frame's.
	Beat metronome.Beat
	// Trees are each task's tree, in the order the tasks were registered, as it was last
	// laid out, those not drawn among them. There are none before the first update.
	Trees []InspectedTree[ID]
	// Reports are those ui logged from the request to the frame's drawing, in the order
	// logged. One logged before is not logged again, so it is not among them.
	Reports []Report
	// Canvas is canvas's inspection of the frame, as canvas's Assets.ReadInspection
	// answered it.
	Canvas canvas.Inspection
}

// String writes the inspection as text: the frame's beat, its reports, one a line after a
// !, and each tree under its number. Canvas's is left to its own String.
func (i Inspection[ID]) String() string {
	var text strings.Builder
	fmt.Fprintf(&text, "frame %d\n", i.Beat.Tick)
	for _, report := range i.Reports {
		fmt.Fprintf(&text, "  ! %s\n", report.Error())
	}
	for index, tree := range i.Trees {
		lines := strings.TrimSuffix(tree.String(), "\n")
		fmt.Fprintf(&text, "\n  tree %d, %s\n", index, strings.ReplaceAll(lines, "\n", "\n  "))
	}
	return text.String()
}
