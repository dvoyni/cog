package ui

import engine "github.com/dvoyni/cog/libs/ui"

// Interaction is one thing that happened to a target, as libs/ui's says.
type Interaction[ID comparable] = engine.Interaction[ID]

// Part is the part of an element a target is, as libs/ui's says.
type Part = engine.Part

// The parts, as libs/ui documents each.
const (
	PartNone            = engine.PartNone
	PartScrollbarXTrack = engine.PartScrollbarXTrack
	PartScrollbarXThumb = engine.PartScrollbarXThumb
	PartScrollbarYTrack = engine.PartScrollbarYTrack
	PartScrollbarYThumb = engine.PartScrollbarYThumb
)

// InteractionKind is what an Interaction says happened.
type InteractionKind = engine.InteractionKind

// The kinds of interactions, as libs/ui documents each.
const (
	InteractionDown        = engine.InteractionDown
	InteractionUp          = engine.InteractionUp
	InteractionClick       = engine.InteractionClick
	InteractionDoubleClick = engine.InteractionDoubleClick
	InteractionLongPress   = engine.InteractionLongPress
	InteractionDragStart   = engine.InteractionDragStart
	InteractionDrag        = engine.InteractionDrag
	InteractionDragEnd     = engine.InteractionDragEnd
	InteractionCancel      = engine.InteractionCancel
	InteractionIn          = engine.InteractionIn
	InteractionHover       = engine.InteractionHover
	InteractionOut         = engine.InteractionOut
	InteractionFocusIn     = engine.InteractionFocusIn
	InteractionFocusOut    = engine.InteractionFocusOut
	InteractionDismiss     = engine.InteractionDismiss
	InteractionAdjust      = engine.InteractionAdjust
	InteractionEditStart   = engine.InteractionEditStart
	InteractionEdit        = engine.InteractionEdit
	InteractionSubmit      = engine.InteractionSubmit
	InteractionEditEnd     = engine.InteractionEditEnd
)
