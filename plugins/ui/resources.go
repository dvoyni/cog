package ui

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// Handlers is the resource holding every event handler ui subscribes, so a plugin
// listed after ui orders its own around them with
// configurator.OrderSubscriptions:
//
//	handlers, _ := configurator.Resource[ui.Handlers]()
//	configurator.OrderSubscriptions(simulate, handlers.Update)
type Handlers struct {
	// Update handles metronome.UpdateEvent: it publishes ReactEvent and then
	// DeclareEvent, and lays out after both. State that a game's own handler of
	// the event computes is declared in the same update only where that handler
	// is ordered before this one.
	Update kernel.Sub[metronome.UpdateEvent]
	// RecordFrame handles canvas.FrameEvent: it draws the trees last laid out.
	RecordFrame kernel.Sub[canvas.FrameEvent]
	// DeliverInspection handles canvas.InspectedEvent: where ui wrote down the frame
	// canvas inspected, for a request of Inspector's, it puts canvas's inspection beside
	// ui's, and publishes InspectedEvent for it.
	DeliverInspection kernel.Sub[canvas.InspectedEvent]
}

// Interactions is the resource of what there is to know of the interface last laid
// out, as the interface of its reads alone: read it under
// kernel.Read[ui.Interactions[ID]]. ID is the game's, as NewPlugin was given it.
// In a job of ReactEvent or DeclareEvent it is what the last update laid out.
type Interactions[ID comparable] interface {
	// Rect answers the rectangle of the element with id, in its screen's units,
	// and whether there is one: the whole rectangle, even where it is cut, and
	// the first declared's where several share the ID, trees in the order their
	// tasks were registered and a parent before its children. An element
	// declared for the first time is found an update later.
	Rect(id ID) (m.Rect, bool)
}

// Inspector is the resource through which a frame is inspected, for an agent's tool or a
// test: RequestInspection asks, and ReadInspection answers what InspectedEvent delivers.
// Both work under its read lock, kernel.Read[*ui.Inspector[ID]], so tasks holding it run
// together, and with ui's own drawing. ID is the game's, as NewPlugin was given it.
type Inspector[ID comparable] = inspector[ID]
