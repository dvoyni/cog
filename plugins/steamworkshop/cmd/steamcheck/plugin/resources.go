package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// Handlers is the resource holding every event handler the plugin
// subscribes, so a plugin listed after it orders its own around them with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Begin handles platform.WindowOpenedEvent: it notes the window, maps the
	// keyboard's keys onto the keyboard gamepad, and prints the language, the
	// player's name and what each button does.
	Begin kernel.Sub[platform.WindowOpenedEvent]
	// Update handles metronome.UpdateEvent: it runs platform's pump and
	// ProcessInput, does what the buttons pressed ask, and runs storefront's
	// pump.
	Update kernel.Sub[metronome.UpdateEvent]
	// PrintText handles input.TextEvent: it prints what was typed.
	PrintText kernel.Sub[input.TextEvent]
	// Clear handles render.FrameEvent: it clears the window, so that each
	// frame presents something for Steam's overlay to draw over.
	Clear kernel.Sub[render.FrameEvent]
	// Quit handles platform.CloseRequestedEvent: it quits Config.Supervisor,
	// whose kernel closes the window as it stops.
	Quit kernel.Sub[platform.CloseRequestedEvent]
}

// checkState is the private resource of the check: the window platformnative
// opened, and the stat's value set last.
type checkState struct {
	window    platform.Window
	statValue int32
}
