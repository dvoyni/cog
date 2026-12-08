package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// Handlers is the resource holding the event handlers the plugin subscribes, so a
// plugin listed after it orders its own around them with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Update handles metronome.UpdateEvent, before ui does: it runs platform's pump
	// and ProcessInput, and counts every counter up by one.
	Update kernel.Sub[metronome.UpdateEvent]
	// React handles ui.ReactEvent: it plays the sound or stops it where the button was
	// clicked, and then runs sfx's Flush.
	React kernel.Sub[ui.ReactEvent]
	// Declare handles ui.DeclareEvent: it declares the counters and the button.
	Declare kernel.Sub[ui.DeclareEvent]
	// ToggleSound handles input.KeyEvent: it plays the sound or stops it as a
	// gamepad's North button is pressed.
	ToggleSound kernel.Sub[input.KeyEvent]
	// Begin handles platform.WindowOpenedEvent: it spawns a counter, and has Space
	// press the keyboard gamepad's North button.
	Begin kernel.Sub[platform.WindowOpenedEvent]
	// CloseWindow handles platform.CloseRequestedEvent: it closes the window.
	CloseWindow kernel.Sub[platform.CloseRequestedEvent]
	// Quit handles platform.WindowClosedEvent: it terminates Config.Supervisor.
	Quit kernel.Sub[platform.WindowClosedEvent]
}
