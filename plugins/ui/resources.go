package ui

import (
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
	// CollectKey, CollectPointerEnter and CollectPointerLeave handle input's KeyEvent,
	// PointerEnterEvent and PointerLeaveEvent, and CollectWindowClose and CollectFocus
	// handle platform's WindowClosedEvent and FocusEvent: they keep what each tells for
	// the next update.
	CollectKey          kernel.Sub[input.KeyEvent]
	CollectPointerEnter kernel.Sub[input.PointerEnterEvent]
	CollectPointerLeave kernel.Sub[input.PointerLeaveEvent]
	CollectWindowClose  kernel.Sub[platform.WindowClosedEvent]
	CollectFocus        kernel.Sub[platform.FocusEvent]
	// DeliverInspection handles canvas.InspectedEvent: where ui wrote down the frame
	// canvas inspected, for a request of Inspector's, it puts canvas's inspection beside
	// ui's, and publishes InspectedEvent for it.
	DeliverInspection kernel.Sub[canvas.InspectedEvent]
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
	// whether there is one.
	Has(id ID, kind InteractionKind, button PointerButton) (Interaction[ID], bool)
	// Clicked answers whether the left button clicked id.
	Clicked(id ID) bool
	// IsPointerTaken answers whether window's pointer is the interface's, as the
	// update's input left it: over an element, whether it has an ID or not, or holding
	// a button for one. The zero Window is the main one, the first opened of those
	// open.
	IsPointerTaken(window platform.Window) bool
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

// Inspector is the resource through which a frame is inspected, for an agent's tool or a
// test: RequestInspection asks, and ReadInspection answers what InspectedEvent delivers.
// Both work under its read lock, kernel.Read[*ui.Inspector[ID]], so tasks holding it run
// together, and with ui's own drawing. ID is the game's, as NewPlugin was given it.
type Inspector[ID comparable] = inspector[ID]
