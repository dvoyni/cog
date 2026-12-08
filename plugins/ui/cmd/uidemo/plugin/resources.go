package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// Handlers is the resource holding the event handlers the plugin subscribes, so a
// plugin listed after it orders its own around them with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Update handles metronome.UpdateEvent, before ui does: it runs platform's pump
	// and ProcessInput.
	Update kernel.Sub[metronome.UpdateEvent]
	// React handles ui.ReactEvent: it notes what the player did, and has ui read the pointer's
	// presses as the drags screen asks.
	React kernel.Sub[ui.ReactEvent]
	// Declare handles ui.DeclareEvent: it declares the screen shown.
	Declare kernel.Sub[ui.DeclareEvent]
	// DeclareInspection handles ui.DeclareEvent, and ReadInspection ui.InspectedEvent:
	// on the inspection screen they ask for an inspection, show it and read it.
	DeclareInspection kernel.Sub[ui.DeclareEvent]
	ReadInspection    kernel.Sub[ui.InspectedEvent]
	// BindKeys handles platform.WindowOpenedEvent: it binds the keys that navigate.
	BindKeys kernel.Sub[platform.WindowOpenedEvent]
	// CloseWindow handles platform.CloseRequestedEvent: it closes the window.
	CloseWindow kernel.Sub[platform.CloseRequestedEvent]
	// Quit handles platform.WindowClosedEvent: it terminates Config.Supervisor.
	Quit kernel.Sub[platform.WindowClosedEvent]
}
