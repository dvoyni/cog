package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
)

// Handlers is the resource holding the event handler the plugin subscribes, so a
// plugin listed after it orders its own around it with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Update handles metronome.UpdateEvent: it runs platform's pump and
	// ProcessInput, and prints what the gamepads did.
	Update kernel.Sub[metronome.UpdateEvent]
}

// printedGamepads is the private resource of what was printed of each gamepad
// connected.
type printedGamepads struct {
	gamepads []printedGamepad
	// lastNumber is the number printed for the gamepad connected last.
	lastNumber int
}

// printedGamepad is one gamepad as it was printed.
type printedGamepad struct {
	gamepad input.Gamepad
	// number names it in what is printed.
	number int
	axes   [len(axisNames)]float32
}
