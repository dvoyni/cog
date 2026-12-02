package ui

import (
	"context"
	"testing"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
)

// makeTestInspectionSlot answers the slot of a call of ui_inspection asking for no path.
func makeTestInspectionSlot() inspectionSlot {
	return capability.MakeSlot[InspectionRequest, capability.InspectionResponse](InspectionRequest{})
}

// collectAnsweredTick gives slot's call up and answers the tick it was answered with, or
// zero when it was not answered.
func collectAnsweredTick(slot inspectionSlot) uint64 {
	given, giveUp := context.WithCancel(context.Background())
	giveUp()
	response, _ := slot.Wait(given)
	return response.Tick
}

// deliverTestFrame delivers the frame of tick, written down for the pending request, and
// answers what calls answers with its inspection.
func deliverTestFrame(t *testing.T, state *inspectionState[int], calls *pendingInspectionCalls, tick uint64) bool {
	t.Helper()
	if !state.deliver(metronome.Beat{Tick: tick}, canvas.Inspection{}) {
		t.Fatalf("the frame of beat %d, written down, was not delivered", tick)
	}
	inspection, _ := state.read(metronome.Beat{Tick: tick})
	return calls.answer(inspection)
}

func TestACallIsAnsweredByAFrameWrittenDownAfterItArmedNeverOneBefore(t *testing.T) {
	state := &inspectionState[int]{request: &requestedInspection{}}
	var calls pendingInspectionCalls

	beforeFrame := makeTestInspectionSlot()
	calls.add(beforeFrame, state.request.setPending())
	state.record(makeFrame(1))
	afterFrame := makeTestInspectionSlot()
	calls.add(afterFrame, state.request.setPending())
	stillWaiting := deliverTestFrame(t, state, &calls, 1)
	state.request.setPending()
	state.record(makeFrame(2))
	stillWaitingAfter := deliverTestFrame(t, state, &calls, 2)

	if !stillWaiting || stillWaitingAfter {
		t.Errorf("a call still waits after frames 1 and 2 answered %t and %t, want true, for the call armed after frame 1, and then false", stillWaiting, stillWaitingAfter)
	}
	for _, test := range []struct {
		name string
		slot inspectionSlot
		want uint64
	}{
		{"armed while its request was pending, before any frame was written down", beforeFrame, 1},
		{"armed once frame 1 was written down, before it was delivered", afterFrame, 2},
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
	state := &inspectionState[int]{request: &requestedInspection{}}
	var calls pendingInspectionCalls
	givenUp := makeTestInspectionSlot()
	calls.add(givenUp, state.request.setPending())
	collectAnsweredTick(givenUp)

	waiting := makeTestInspectionSlot()
	calls.add(waiting, state.request.setPending())

	if len(calls.entries) != 1 || calls.entries[0].slot != waiting {
		t.Errorf("the calls waiting are %+v, want the one that still waits", calls.entries)
	}
	state.record(makeFrame(1))
	if deliverTestFrame(t, state, &calls, 1) {
		t.Error("a call still waits once the one waiting was answered")
	}
	if got := collectAnsweredTick(waiting); got != 1 {
		t.Errorf("the call waiting was answered with beat %d, want 1", got)
	}
}
