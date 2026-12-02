package render

import (
	"slices"

	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
)

// inspectionSlot is the slot of a call of render_inspection.
type inspectionSlot = capability.Slot[InspectionRequest, capability.InspectionResponse]

// pendingInspectionCalls is the private resource of render_inspection's calls
// waiting for their frame's inspection, each by its slot and the tick of the
// first frame whose inspection serves it. A call that gave up is dropped when
// another call arms, or when an inspection is delivered.
type pendingInspectionCalls struct {
	entries []pendingInspectionCallEntry
}

// add keeps slot's call until the inspection of a frame of firstTick or
// later is delivered, and drops the calls that gave up.
func (c *pendingInspectionCalls) add(slot inspectionSlot, firstTick uint64) {
	c.entries = slices.DeleteFunc(c.entries, pendingInspectionCallEntry.isGivenUp)
	c.entries = append(c.entries, pendingInspectionCallEntry{slot: slot, firstTick: firstTick})
}

// answer answers, with the text and beat of the inspection of the frame of
// beat, which inspector delivers, every call that frame serves, and drops
// them and the calls that gave up. It reads nothing while no call waits.
func (c *pendingInspectionCalls) answer(inspector *inspector, beat metronome.Beat) {
	if len(c.entries) == 0 {
		return
	}
	inspection, ok := inspector.read(beat)
	if !ok {
		return
	}
	response := capability.InspectionResponse{Tick: inspection.Beat.Tick, InterpolatedTick: inspection.Beat.InterpolatedTick}
	c.entries = slices.DeleteFunc(c.entries, func(entry pendingInspectionCallEntry) bool {
		if entry.isGivenUp() {
			return true
		}
		if inspection.Beat.Tick < entry.firstTick {
			return false
		}
		if response.Text == "" {
			response.Text = inspection.String()
		}
		entry.slot.Answer(response, nil)
		return true
	})
}

// pendingInspectionCallEntry is one call of render_inspection waiting in
// pendingInspectionCalls: its slot, and the tick of the first frame whose
// inspection serves it.
type pendingInspectionCallEntry struct {
	slot      inspectionSlot
	firstTick uint64
}

// isGivenUp answers whether the entry's call has given up waiting.
func (e pendingInspectionCallEntry) isGivenUp() bool {
	_, waiting := e.slot.Request()
	return !waiting
}
