package headless_test

import (
	"fmt"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/sfx"
	"github.com/dvoyni/cog/plugins/sfx/headless"
)

// spawn spawns, through a supervisor of its own, plugins after the headless
// plugin, under config, and fails the test when the spawn fails.
func spawn(t testing.TB, config *headless.Config, plugins ...kernel.Plugin) {
	t.Helper()
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(func() {
		supervisor.Terminate()
		<-supervisor.Done()
	})
	if _, err := supervisor.Spawn(map[kernel.PluginName]any{headless.PluginName: config}, 1, append([]kernel.Plugin{headless.NewPlugin()}, plugins...)...); err != nil {
		t.Fatal(err)
	}
}

func TestTheBackendTakesZeroAsFortyEightKilohertz(t *testing.T) {
	var backend *headless.Backend
	spawn(t, &headless.Config{TakeBackend: func(taken *headless.Backend) { backend = taken }})

	if got := backend.Device().SampleRate; got != 48000 {
		t.Fatalf("a SampleRate of zero's device reports %d Hz, want 48000", got)
	}
}

func TestANegativeSampleRatePanicsInInit(t *testing.T) {
	defer func() {
		if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), "SampleRate") {
			t.Fatalf("spawning with a SampleRate of -1 panicked with %v, want a panic naming SampleRate", recovered)
		}
	}()
	spawn(t, &headless.Config{SampleRate: -1})
}

// The backend TakeBackend is handed is the one sfx is bound to: a binding
// listed after the plugin is handed it as what it replaces.
func TestTheBackendTakenIsTheOneBound(t *testing.T) {
	var taken *headless.Backend
	var replaced sfx.BackendSocket
	spawn(t, &headless.Config{TakeBackend: func(backend *headless.Backend) { taken = backend }},
		platform.NewPlugin(), sfx.NewPlugin(), wrapper{replaced: &replaced})

	if taken == nil || replaced != sfx.BackendSocket(taken) {
		t.Fatalf("sfx was bound to %v, and TakeBackend handed %v", replaced, taken)
	}
}

// wrapper is a plugin binding sfx.BackendSocket after the headless plugin,
// keeping what it replaces and answering it unchanged.
type wrapper struct {
	replaced *sfx.BackendSocket
}

func (wrapper) Name() kernel.PluginName { return "wrapper" }

func (wrapper) Dependencies() []kernel.PluginName { return nil }

func (w wrapper) Init(configurator *kernel.Configurator, _ any) error {
	configurator.BindSocket(func(replaced sfx.BackendSocket, bound, declared bool) sfx.BackendSocket {
		*w.replaced = replaced
		return replaced
	})
	return nil
}

func (wrapper) Start(*kernel.Kernel) error { return nil }

func (wrapper) Stop(*kernel.Kernel) error { return nil }

func (wrapper) Destroy() error { return nil }
