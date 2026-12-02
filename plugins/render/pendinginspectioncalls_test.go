package render

import (
	"context"
	"testing"

	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
)

// makeTestInspectionSlot answers the slot of a call of render_inspection
// asking for no path.
func makeTestInspectionSlot() inspectionSlot {
	return capability.MakeSlot[InspectionRequest, capability.InspectionResponse](InspectionRequest{})
}

// collectAnsweredTick gives slot's call up and answers the tick it was
// answered with, or zero when it was not answered.
func collectAnsweredTick(slot inspectionSlot) uint64 {
	given, giveUp := context.WithCancel(context.Background())
	giveUp()
	response, _ := slot.Wait(given)
	return response.Tick
}

func TestACallIsAnsweredByTheFrameItsRequestJoinsOrTheNextToBeginNeverOneEndedBeforeIt(t *testing.T) {
	var inspector inspector
	var calls pendingInspectionCalls
	inspector.begin(metronome.Beat{Tick: 1})

	whileRecording := makeTestInspectionSlot()
	calls.add(whileRecording, inspector.request())
	inspector.begin(metronome.Beat{Tick: 2})
	joining := makeTestInspectionSlot()
	calls.add(joining, inspector.request())
	inspector.finish()
	afterEnd := makeTestInspectionSlot()
	calls.add(afterEnd, inspector.request())
	calls.answer(&inspector, metronome.Beat{Tick: 2})
	inspector.begin(metronome.Beat{Tick: 3})
	inspector.finish()
	calls.answer(&inspector, metronome.Beat{Tick: 3})

	for _, test := range []struct {
		name string
		slot inspectionSlot
		want uint64
	}{
		{"armed while frame 1 recorded uninspected", whileRecording, 2},
		{"armed while frame 2 recorded inspected", joining, 2},
		{"armed once frame 2 ended, before its inspection was answered", afterEnd, 3},
	} {
		if got := collectAnsweredTick(test.slot); got != test.want {
			t.Errorf("a call %s was answered with beat %d, want %d", test.name, got, test.want)
		}
	}
	if len(calls.entries) != 0 {
		t.Errorf("%d calls still wait once each was answered", len(calls.entries))
	}
}

func TestACallThatGaveUpIsDroppedWhenAnotherArmsAndAnsweredNoMore(t *testing.T) {
	var inspector inspector
	var calls pendingInspectionCalls
	givenUp := makeTestInspectionSlot()
	calls.add(givenUp, inspector.request())
	collectAnsweredTick(givenUp)

	waiting := makeTestInspectionSlot()
	calls.add(waiting, inspector.request())

	if len(calls.entries) != 1 || calls.entries[0].slot != waiting {
		t.Errorf("the calls waiting are %+v, want the one that still waits", calls.entries)
	}
	collectAnsweredTick(waiting)
}
