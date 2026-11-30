package ui

import engine "github.com/dvoyni/cog/libs/ui"

// Interaction is one thing that happened to a target, as libs/ui's says.
type Interaction[ID comparable] = engine.Interaction[ID]

// InteractionKind is what an Interaction says happened.
type InteractionKind = engine.InteractionKind

// The kinds of interactions, as libs/ui documents each.
const (
	InteractionDown     = engine.InteractionDown
	InteractionUp       = engine.InteractionUp
	InteractionClick    = engine.InteractionClick
	InteractionFocusIn  = engine.InteractionFocusIn
	InteractionFocusOut = engine.InteractionFocusOut
)
