package canvastest_test

import (
	"testing"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/metronome"
)

func TestAFixedStepTrackOfOneFramesIntervalBeatsOnceInEachStepBeforeCanvasRecordsTheFrame(t *testing.T) {
	h := canvastest.NewHarness(t)
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
	plugin := &updateCountingPlugin{}
	h.Spawn(nil, nil, plugin)

	for step := range int32(3) {
		var updatesBeforeRecording int32
		h.Record(func(canvas.CommandList) { updatesBeforeRecording = plugin.updateCount.Load() })
		h.Step()

		if updatesBeforeRecording != step+1 {
			t.Errorf("step %d recorded its frame after %d updates, want %d", step+1, updatesBeforeRecording, step+1)
		}
	}
}
