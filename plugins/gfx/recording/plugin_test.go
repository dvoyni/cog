package recording_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

func TestThePluginBindsGfxToTheInstanceItHandsToTakeInstance(t *testing.T) {
	var taken *recording.Instance
	spawnWithGfx(t, &recording.Config{TakeInstance: func(instance *recording.Instance) { taken = instance }})

	if taken == nil {
		t.Fatal("TakeInstance was not handed the instance")
	}
	want := []recording.CallKind{recording.CallKindRequestAdapter, recording.CallKindRequestDevice}
	calls := taken.Recording().Calls
	if len(calls) < len(want) || calls[0].Kind != want[0] || calls[1].Kind != want[1] {
		t.Errorf("the instance recorded %v first, want gfx's Start to request the adapter and the device on it", calls)
	}
}

func TestThePluginRunsWithNoConfig(t *testing.T) {
	spawnWithGfx(t, nil)
}

// spawnWithGfx spawns platform, metronome, gfx and the recording plugin with
// config, quit when the test ends, and fails the test when the spawn fails.
func spawnWithGfx(t *testing.T, config *recording.Config) {
	t.Helper()
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Terminate)
	configs := map[kernel.PluginName]any{}
	if config != nil {
		configs[recording.PluginName] = config
	}
	_, err := supervisor.Spawn(configs, 1, platform.NewPlugin(), metronome.NewPlugin(), gfx.NewPlugin(), recording.NewPlugin())
	if err != nil {
		t.Fatal(err)
	}
}
