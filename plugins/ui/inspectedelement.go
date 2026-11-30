package ui

import (
	"fmt"
	"strings"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// InspectedElement is one element of an InspectedTree: what it was declared as and what
// layout made of it, as libs/ui's InspectedElement says, in the units of the tree's
// screen, with where it is seen and what it drew.
type InspectedElement[ID comparable] struct {
	engine.InspectedElement[ID, canvas.Material]
	// WindowRect is its whole rectangle in the points of the tree's Window, which the
	// pointer's place is given in, the rectangle around it where the camera is turned.
	// It is absent where the tree is seen in no window, and for an element that is not
	// Active.
	WindowRect m.Maybe[m.Rect]
	// Entries are the entries of canvas's inspection its visual recorded, none where it
	// recorded nothing. Each camera that takes their layer drew or culled them.
	Entries InspectedEntryRange
}

// String writes the element as text, as libs/ui's does, and then, each on a line after a
// ·, its rectangle in its window and the canvas entries it drew, where it has them.
func (e InspectedElement[ID]) String() string {
	var text strings.Builder
	text.WriteString(e.InspectedElement.String())
	if rect, ok := e.WindowRect.Get(); ok {
		fmt.Fprintf(&text, "\n    · in its window at (%g, %g) %g×%g", rect.X, rect.Y, rect.Width, rect.Height)
	}
	switch last := e.Entries.To - 1; {
	case last > e.Entries.From:
		fmt.Fprintf(&text, "\n    · drew canvas entries %d–%d of command list %d", e.Entries.From, last, e.Entries.CommandListIndex)
	case last == e.Entries.From:
		fmt.Fprintf(&text, "\n    · drew canvas entry %d of command list %d", last, e.Entries.CommandListIndex)
	}
	return text.String()
}

// InspectedEntryRange names entries of a frame's canvas inspection, recorded one after
// another: those of CommandListIndex whose IndexInCommandList is from From up to, and not
// including, To.
type InspectedEntryRange struct {
	CommandListIndex int
	From             int
	To               int
}

// InspectedDeclaration is what an InspectedElement was declared as, as libs/ui's says.
type InspectedDeclaration[ID comparable] = engine.InspectedDeclaration[ID, canvas.Material]

// InspectedLength is a length of an InspectedDeclaration, as libs/ui's says.
type InspectedLength = engine.InspectedLength

// InspectedSizes are the sizes layout found for an InspectedElement, as libs/ui's says.
type InspectedSizes = engine.InspectedSizes

// InspectedScrollArea is how an InspectedElement is scrolled, as libs/ui's says.
type InspectedScrollArea = engine.InspectedScrollArea

// InspectedEdit is how an InspectedElement is edited, as libs/ui's says.
type InspectedEdit = engine.InspectedEdit
