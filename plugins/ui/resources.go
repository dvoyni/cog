package ui

import (
	"iter"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// Handlers is the resource holding every event handler ui subscribes, so a plugin
// listed after ui orders its own around them with
// configurator.OrderSubscriptions:
//
//	handlers, _ := configurator.Resource[ui.Handlers]()
//	configurator.OrderSubscriptions(simulate, handlers.Update)
type Handlers struct {
	// Update handles metronome.UpdateEvent: it applies what the player did, publishes
	// ReactEvent and then DeclareEvent, and lays out after both. State that a game's own handler of
	// the event computes is declared in the same update only where that handler
	// is ordered before this one.
	Update kernel.Sub[metronome.UpdateEvent]
	// RecordFrame handles canvas.FrameEvent: it draws the trees last laid out.
	RecordFrame kernel.Sub[canvas.FrameEvent]
	// CollectKey, CollectText, CollectScroll, CollectPointerEnter and CollectPointerLeave handle
	// input's KeyEvent, TextEvent, ScrollEvent, PointerEnterEvent and PointerLeaveEvent, and
	// CollectWindowClose handles platform's WindowClosedEvent: they keep what each tells for the
	// next update.
	CollectKey          kernel.Sub[input.KeyEvent]
	CollectText         kernel.Sub[input.TextEvent]
	CollectScroll       kernel.Sub[input.ScrollEvent]
	CollectPointerEnter kernel.Sub[input.PointerEnterEvent]
	CollectPointerLeave kernel.Sub[input.PointerLeaveEvent]
	CollectWindowClose  kernel.Sub[platform.WindowClosedEvent]
	// DeliverInspection handles canvas.InspectedEvent: where ui wrote down the frame
	// canvas inspected, for a request of Inspector's, it puts canvas's inspection beside
	// ui's, and publishes InspectedEvent for it.
	DeliverInspection kernel.Sub[canvas.InspectedEvent]
}

// FocusKeys is the resource of which keys, gamepad buttons and sticks move focus, press what has
// it, scroll around it and dismiss what keeps it inside, as the interface of its reads alone:
// ElevateFocusKeys answers its writing side from a write handle, and the next update goes by
// what the game wrote. They do nothing in a window where nothing has focus, so a game leaves
// them alone there where Interactions.Focused answers one, but for those of NavigationDismiss,
// which are the game's unless an element keeps focus inside.
//
// Unless the game writes others, the d-pad and the left stick of any gamepad move focus the
// way they are pushed, the right stick scrolls, the button that means yes on it presses and the
// one that means no dismisses, as input.KeyGamepadOK and input.KeyGamepadCancel, and nothing
// moves focus to the next element or the previous, or scrolls by a page. A keyboard plays as a
// gamepad through input.KeyboardGamepad, so a key of it needs no binding here.
type FocusKeys interface {
	// Keys answers the keys and buttons bound to action, in the order they were given.
	Keys(action NavigationAction) iter.Seq[input.Key]
	// MoveStick answers the stick that moves focus, StickNone where none does. Pushed past
	// Config.StickThreshold it is held in that direction.
	MoveStick() Stick
	// ScrollStick answers the stick that scrolls what is around focus, StickNone where none
	// does. Pushed past Config.StickThreshold it scrolls, the faster the further it is pushed,
	// at its end by Config.StickScrollSpeed.
	ScrollStick() Stick
	// Gamepad answers the one gamepad whose buttons and sticks drive the interface, the zero
	// one where any's do.
	Gamepad() input.Gamepad
}

// ElevateFocusKeys answers the FocusKeys a job holds the write lock on as a
// WriteFocusKeys. Only the write handle gives it, so a job holding the read lock cannot
// change a binding.
func ElevateFocusKeys(handle kernel.Write[FocusKeys]) WriteFocusKeys {
	return focusKeysWriter{focusKeys: handle.Get().(*focusKeys)}
}

// WriteFocusKeys is FocusKeys's writing side, which ElevateFocusKeys answers; it is no
// resource. It is valid only while the job that elevated it runs. A key held as its
// binding changes stays held until it is let go of.
type WriteFocusKeys interface {
	FocusKeys
	// SetKeys binds keys to action, in place of those bound to it, none unbinding them.
	// Each is a single key: there are no chords. A gamepad button held moves focus or scrolls
	// again as Config says, and a key of the keyboard as the system repeats it; neither presses or
	// dismisses again until it is pressed anew. A key of the keyboard pressed while a text field of
	// its window is edited does, until it is released, only what is of an action that
	// ActsWhileTyping, and nothing where it prints a character, as input.Key.PrintsCharacter says,
	// or edits, as the modifier keys count to: a Shift bound to NavigationNext ends no editing as a
	// capital is typed. One mapped through input.KeyboardGamepad to a button given here acts alike,
	// from the update after. A mouse's button and an action that is none panic.
	SetKeys(action NavigationAction, keys ...input.Key)
	// SetMoveStick has stick move focus, StickNone for neither. A Stick that is none of
	// them panics.
	SetMoveStick(stick Stick)
	// SetScrollStick has stick scroll what is around focus, StickNone for neither. A Stick
	// that is none of them panics.
	SetScrollStick(stick Stick)
	// SetGamepad has gamepad's buttons and sticks alone drive the interface, or any's for the
	// zero one. A gamepad that disconnects is plugged back in as another. Keys of the
	// keyboard drive it all the same.
	SetGamepad(gamepad input.Gamepad)
}

// Interactions is the resource of what the player did to the interface and of where it
// is, as the interface of its reads alone: read it under
// kernel.Read[ui.Interactions[ID]]. ID is the game's, as NewPlugin was given it.
//
// What the player did is what the update's input did to the interface as the update
// before laid it out: there from the update's ReactEvent until the next's. It is done to
// a target, the topmost element under the pointer or the nearest around it that has an
// ID, as libs/ui's PlacedTrees.FindTarget says.
type Interactions[ID comparable] interface {
	// All answers everything that happened, in the order it did. It is ui's own list,
	// valid while the lock is held, and not to be changed.
	All() []Interaction[ID]
	// Has answers the latest interaction of kind with id that button caused, and
	// whether there is one. A part of the element, as its scrollbar's thumb, is not it.
	Has(id ID, kind InteractionKind, button PointerButton) (Interaction[ID], bool)
	// Clicked answers whether the left button clicked id, and no part of it.
	Clicked(id ID) bool
	// IsPointerTaken answers whether window's pointer is the interface's, as the
	// update's input left it: over an element, whether it has an ID or not, or holding
	// a button for one. The wheel over an element is the interface's too, whether anything
	// scrolls by it or not. The zero Window is the main one, the first opened of those
	// open.
	IsPointerTaken(window platform.Window) bool
	// Focused answers the ID of the element that has window's focus, and whether one does.
	// It is as the last layout left it or, where the update's input moved it since, as that
	// did. Where one does, what FocusKeys binds is the interface's in that window, but for
	// what dismisses where no element keeps focus inside, and otherwise the game's. The zero
	// Window is the main one, as for IsPointerTaken.
	Focused(window platform.Window) (ID, bool)
	// FocusInUse answers the ID of the element that has focus in the window navigation was used
	// in last, and whether there is one and no pointer was moved or pressed since, in whichever
	// window. The focused look then shows on it, and a tooltip is for it, as HoverTracker has
	// it, rather than for what the pointer is on.
	FocusInUse() (ID, bool)
	// Editing answers the ID of the text field edited in window, and whether one is, as the
	// update's input left it. While one is, what the player types in the window is the
	// interface's, so a game that reads keys leaves them alone there. ui tells input, whose
	// EditedTextFields then holds the keyboard gamepad off, but for the buttons that end the
	// editing, and shows platform's OnScreenKeyboard in the window, beside the field's caret,
	// from the update editing starts in to the one it ends in. The zero Window is the main one, as
	// for IsPointerTaken.
	Editing(window platform.Window) (ID, bool)
	// Selection answers where what is selected in the text field with id reaches from and to, in
	// bytes of its text as the update's input left it, which the last InteractionEdit told, and
	// whether the field is edited. The caret is at to, as Tree.SetSelection puts it, given both: to
	// is before from where the player selects backwards, so what is selected is the text between
	// min and max of the two, and it is from while nothing is. A field not edited has neither.
	Selection(id ID) (from, to int, isEdited bool)
	// Rect answers the rectangle of the element with id, in its screen's units,
	// and whether there is one: the whole rectangle, even where it is cut, and
	// the first declared's where several share the ID, trees in the order their
	// tasks were registered and a parent before its children. In a job of ReactEvent
	// or DeclareEvent it is where the last update laid the element out, so one
	// declared for the first time is found an update later.
	//
	// An ID makes an element a target, so one given for this alone goes with
	// IgnoreHitTest.
	Rect(id ID) (m.Rect, bool)
	// ScrollPosition answers how far the scroll area with id has moved its content along
	// each axis and how far it can, in its screen's units, as it was last laid out, and
	// whether there is one. Where several share the ID it is the first declared, as for
	// Rect, that scrolls.
	ScrollPosition(id ID) (position, furthest m.Vec2, isDeclared bool)
}

// ElevateInteractions answers the Interactions a job holds the write lock on as a
// WriteInteractions. Only the write handle gives it, so a job holding the read lock cannot
// change how the pointer's presses are read.
func ElevateInteractions[ID comparable](handle kernel.Write[Interactions[ID]]) WriteInteractions[ID] {
	return interactionsWriter[ID]{interactions: handle.Get().(*interactions[ID])}
}

// WriteInteractions is Interactions's writing side, which ElevateInteractions answers; it is no
// resource. It is valid only while the job that elevated it runs. What it sets holds from the
// next update on, in place of what Config gave, for the holds already held too, as a game that
// switches between the mouse and touch wants.
type WriteInteractions[ID comparable] interface {
	Interactions[ID]
	// SetDragThreshold sets Config.DragThreshold, zero meaning 4. Below zero, infinite and NaN it
	// panics.
	SetDragThreshold(points float32)
	// SetLongPressTime sets Config.LongPressTime, zero turning long presses off. Below zero it
	// panics.
	SetLongPressTime(duration time.Duration)
}
