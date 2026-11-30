package ui

import engine "github.com/dvoyni/cog/libs/ui"

// VisualStateFlags are conditions an element is in that can change its look, which
// Element.State changes, Element.StateParams gives params for and a Visual is told in
// DrawnElement, as libs/ui's says.
type VisualStateFlags = engine.VisualStateFlags

// The visual states, the lowest first, as libs/ui documents each. Of those an element
// is in, the highest it has params for decides.
const (
	VisualStateFlagDisabled = engine.VisualStateFlagDisabled
	VisualStateFlagActive   = engine.VisualStateFlagActive
	VisualStateFlagFocused  = engine.VisualStateFlagFocused
	VisualStateFlagHovered  = engine.VisualStateFlagHovered
	VisualStateFlagPressed  = engine.VisualStateFlagPressed
	VisualStateFlagEditing  = engine.VisualStateFlagEditing

	// VisualStateFlagUserDefinedBase is the lowest state a game may define for
	// itself, its others being the bits above it.
	VisualStateFlagUserDefinedBase = engine.VisualStateFlagUserDefinedBase
)
