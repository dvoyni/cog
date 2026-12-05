package ui

import "github.com/dvoyni/cog/libs/m"

// InteractionKind is what an Interaction says happened to a target.
type InteractionKind uint8

const (
	// InteractionDown is a press of a button on the target, which holds the button
	// from then on. NavigationPress is one of the left button on what has focus, wherever
	// the pointer is.
	InteractionDown InteractionKind = iota + 1
	// InteractionUp is the release of a button the target holds, wherever the
	// pointer is by then, a long press's too.
	InteractionUp
	// InteractionClick is a button the target holds released over it, or over
	// another element with its ID, or NavigationPress released while it has focus. It
	// comes after its InteractionUp.
	InteractionClick
	// InteractionDoubleClick is a second click soon after another, as
	// Interface.SetDoubleClickTime says, by the same button, pressed no further from
	// where it was pressed first than Interface.SetDragThreshold says, with no press
	// between. It comes after its InteractionClick, and the next click is a first again.
	InteractionDoubleClick
	// InteractionLongPress is a button the target holds kept within the drag threshold of
	// where it was pressed for as long as Interface.SetLongPressTime says, told once, as an
	// update ends or as the button is released. Its release is told by InteractionUp and is no
	// click; moved past the threshold, it may still drag a Draggable target.
	InteractionLongPress
	// InteractionDragStart is the beginning of a drag of a Draggable element. It tells
	// of no movement: the InteractionDrag or InteractionDragEnd after it has all since
	// the press.
	InteractionDragStart
	// InteractionDrag comes in every update that ends with the drag still on, the one
	// it began in too, its movement zero where the pointer stays.
	InteractionDrag
	// InteractionDragEnd is the release of a drag, with the movement since the last
	// InteractionDrag. An InteractionUp comes after it, and no InteractionClick.
	InteractionDragEnd
	// InteractionCancel is a hold lost, in place of its InteractionUp and, for a drag,
	// its InteractionDragEnd: the window closed, the release made up, the window's
	// pointer locked, every element with the ID disabled, the button pressed again, its
	// release having gone unseen, or content that Element.DragScroll lets it drag dragged by
	// it. Nothing more comes of that press.
	InteractionCancel
	// InteractionIn is the pointer's coming onto the target, InteractionHover its being
	// there as an update's input ends, the one it came in too, and InteractionOut its
	// going off it: elsewhere, out of the window or into its lock, or with the target
	// disabled, gone or moved from under it. Moving between elements with one ID is none
	// of them. They come after all the update's presses and releases, an InteractionOut
	// before the InteractionIn of the next target, and a button held changes none of it.
	InteractionIn
	InteractionHover
	InteractionOut
	// InteractionFocusIn is focus arriving at the target, and InteractionFocusOut its
	// leaving it, which comes first where it moves from one to another. No button causes
	// either.
	InteractionFocusIn
	InteractionFocusOut
	// InteractionDismiss is the player asking, by NavigationDismiss, for the target, the
	// innermost element that keeps focus inside it, to be closed or left. No button causes
	// it.
	InteractionDismiss
	// InteractionAdjust is a direction that the target, which has focus, took for itself, as
	// Element.AdjustableX has it do, at its press and each time it repeats. No button causes
	// it.
	InteractionAdjust
	// InteractionEditStart is the beginning of a text field's being edited, and
	// InteractionEditEnd its end. No button causes either, nor the two between.
	InteractionEditStart
	// InteractionEdit is a change the player makes to a text field's text, which Text then
	// is. The field shows it once it is declared with it.
	InteractionEdit
	// InteractionSubmit is the player saying that a text field's text is finished. An
	// InteractionEditEnd comes after it.
	InteractionSubmit
	InteractionEditEnd
)

// Interaction is one thing that happened to a target, which Interface.ApplyInput
// answers.
type Interaction[I comparable] struct {
	// ID is the target's, and Part the part of it the target is, as the thumb of a scroll area's
	// scrollbar.
	ID   I
	Kind InteractionKind
	Part Part
	// Button is the one that caused it, ButtonNone where none did.
	Button PointerButton
	// Direction is the one an InteractionAdjust tells of, zero for any other kind.
	Direction NavigationAction
	// Position is where the pointer was, in the units of the target's screen, as
	// Rect is.
	Position m.Vec2
	// Rect is the target's whole rectangle, or, where its tree no longer declares
	// it, the last one it had.
	Rect m.Rect
	// PressPosition is where the button was pressed, Movement how far the pointer moved
	// since the drag's last interaction that told of any, both in the units of the
	// screen, and DropTarget the ID of the target under the pointer, if there is one,
	// whether it is disabled or not. They are a drag's, zero for any kind but
	// InteractionDragStart, InteractionDrag and InteractionDragEnd.
	PressPosition m.Vec2
	Movement      m.Vec2
	DropTarget    m.Maybe[I]
	// Text is a text field's new text. It is InteractionEdit's, empty for any other kind.
	Text string
}
