package metronome

import "context"

// WaitSteppedOnce waits on the plugin's pause state until every step once
// asked has settled, as metronome_time's body does, or until ctx ends.
func (p *Plugin) WaitSteppedOnce(ctx context.Context) error { return p.pauseState.waitSteppedOnce(ctx) }
