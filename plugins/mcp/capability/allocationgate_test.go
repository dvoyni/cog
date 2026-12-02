package capability_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
)

// A provider's beat allocates nothing while no call is made, its capabilities
// bound and a Caller declaring mcp's socket, or none, as in a game that does
// not list mcp. Under the race detector it runs and checks no count.
func TestNothingAllocatesWhileNoCallIsMade(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins []kernel.Plugin
	}{
		{"with a Caller", []kernel.Plugin{&callerPlugin{}}},
		{"with no declarer", nil},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := spawn(t, test.plugins...)
			signal := kernel.NewSignal()
			beat := func() {
				_, done := h.kernel.Publish(beatEvent{})
				h.kernel.Notify(signal, done)
				<-signal.C()
			}
			for range 8 {
				beat()
			}
			if allocations := testing.AllocsPerRun(100, beat); allocations != 0 && !raceEnabled {
				t.Errorf("a beat allocated %v times, want none", allocations)
			}
		})
	}
}
