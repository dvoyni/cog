package ui

import (
	"errors"
	"sync"
	"testing"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

// makeFrame answers the inspection of frame tick, as it is written down.
func makeFrame(tick uint64) Inspection[int] {
	return Inspection[int]{Beat: metronome.Beat{Tick: tick}}
}

func TestADeliveryForgetsTheOtherFramesAndWhatIsWrittenDownAfterIt(t *testing.T) {
	inspector := &inspector[int]{request: &inspectionRequest{}}
	inspector.RequestInspection()
	inspector.record(makeFrame(1))
	inspector.request.addReport(Report{Err: errors.New("between the frames")})
	inspector.record(makeFrame(2))
	inspector.record(makeFrame(3))

	if inspector.deliver(metronome.Beat{Tick: 4}, canvas.Inspection{}) {
		t.Error("a frame not written down was delivered")
	}
	if len(inspector.recordedFrames) != 0 {
		t.Errorf("%d frames up to one canvas inspected are kept, want none", len(inspector.recordedFrames))
	}

	inspector.record(makeFrame(5))
	inspector.record(makeFrame(6))
	if !inspector.deliver(metronome.Beat{Tick: 5}, canvas.Inspection{}) {
		t.Fatal("the frame written down was not delivered")
	}
	// A frame drawn as the request was delivered, and a report logged then.
	inspector.record(makeFrame(6))
	inspector.request.addReport(Report{Err: errors.New("after the delivery")})

	if written, err := inspector.ReadInspection(InspectedEvent{Beat: metronome.Beat{Tick: 5}}); err != nil || len(written.Reports) != 1 {
		t.Errorf("read %+v, %v, want frame 5 with the report logged since the request", written, err)
	}
	if len(inspector.recordedFrames) != 0 || len(inspector.request.reports) != 0 {
		t.Errorf("%d frames and %d reports are kept for the next request, want none", len(inspector.recordedFrames), len(inspector.request.reports))
	}
	inspector.drop(metronome.Beat{Tick: 5})
	if _, err := inspector.ReadInspection(InspectedEvent{Beat: metronome.Beat{Tick: 5}}); err == nil {
		t.Error("the inspection was read once dropped")
	}
}

// Whatever jobs do with it at once, under its read lock and the reporter's, each inspection
// is of the frame asked about.
func TestAnInspectorIsUsedByManyJobsAtOnce(t *testing.T) {
	inspector := &inspector[int]{request: &inspectionRequest{}}
	var jobs sync.WaitGroup
	for range 4 {
		jobs.Go(func() {
			for tick := range uint64(500) {
				inspector.RequestInspection()
				inspector.request.addReport(Report{Err: errors.New("a mistake")})
				inspector.record(makeFrame(tick))
				inspector.deliver(metronome.Beat{Tick: tick}, canvas.Inspection{})
				if written, err := inspector.ReadInspection(InspectedEvent{Beat: metronome.Beat{Tick: tick}}); err == nil && written.Beat.Tick != tick {
					t.Errorf("read frame %d for frame %d", written.Beat.Tick, tick)
				}
				inspector.drop(metronome.Beat{Tick: tick})
			}
		})
	}
	jobs.Wait()
}
