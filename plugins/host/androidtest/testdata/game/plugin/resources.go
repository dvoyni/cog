package plugin

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
)

// Handlers is the resource holding the update handler the plugin subscribes,
// so a plugin listed after it orders its own around it with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Update handles metronome.UpdateEvent: it runs platform's pump and
	// ProcessInput, and acts on the keys pressed.
	Update kernel.Sub[metronome.UpdateEvent]
}
