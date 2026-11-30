package ui

import "github.com/dvoyni/cog/libs/m"

// InteractionKind is what an Interaction says happened to a target.
type InteractionKind uint8

const (
	// InteractionDown is a press of a button on the target, which holds the button
	// from then on.
	InteractionDown InteractionKind = iota + 1
	// InteractionUp is the release of a button the target holds, wherever the
	// pointer is by then.
	InteractionUp
	// InteractionClick is a button the target holds released over it, or over
	// another element with its ID. It comes after its InteractionUp.
	InteractionClick
	// InteractionFocusIn is focus arriving at the target, and InteractionFocusOut its
	// leaving it, which comes first where it moves from one to another. No button causes
	// either.
	InteractionFocusIn
	InteractionFocusOut
)

// Interaction is one thing that happened to a target, which Interface.ApplyInput
// answers.
type Interaction[I comparable] struct {
	// ID is the target's.
	ID   I
	Kind InteractionKind
	// Button is the one that caused it, ButtonNone where none did.
	Button PointerButton
	// Position is where the pointer was, in the units of the target's screen, as
	// Rect is.
	Position m.Vec2
	// Rect is the target's whole rectangle, or, where its tree no longer declares
	// it, the last one it had.
	Rect m.Rect
}
