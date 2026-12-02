package rendertest_test

import (
	"slices"
	"testing"

	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

func TestAFixedStepTrackOfOneFramesIntervalBeatsOnceInEachStepBeforeTheFrameIsDrawn(t *testing.T) {
	h := rendertest.NewHarness(t)
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
	plugin := &beatNotingPlugin{}
	h.Spawn(nil, plugin)

	for range 3 {
		h.Step()
	}

	want := []string{"update 1", "frame 1", "update 2", "frame 2", "update 3", "frame 3"}
	if !slices.Equal(plugin.beats, want) {
		t.Errorf("three steps beat %q, want %q", plugin.beats, want)
	}
}
