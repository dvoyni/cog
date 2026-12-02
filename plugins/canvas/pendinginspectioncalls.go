package canvas

import (
	"slices"

	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/render"
)

// inspectionSlot is the slot of a call of canvas_inspection.
type inspectionSlot = capability.Slot[InspectionRequest, capability.InspectionResponse]

// pendingInspectionCalls is the private resource of canvas_inspection's calls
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

// answer answers, with inspection's text, canvas's layer and then render's,
// each under its heading, and its beat, every call its frame serves, and
// drops them and the calls that gave up. It answers whether a call still
// waits, for a later frame. It writes the text only when it answers a call.
func (c *pendingInspectionCalls) answer(inspection Inspection) bool {
	response := capability.InspectionResponse{Tick: inspection.Beat.Tick, InterpolatedTick: inspection.Beat.InterpolatedTick}
	c.entries = slices.DeleteFunc(c.entries, func(entry pendingInspectionCallEntry) bool {
		if entry.isGivenUp() {
			return true
		}
		if inspection.Beat.Tick < entry.firstTick {
			return false
		}
		if response.Text == "" {
			response.Text = capability.JoinInspectionLayers(
				capability.InspectionLayer{Plugin: PluginName, Text: inspection.String()},
				capability.InspectionLayer{Plugin: render.PluginName, Text: inspection.Render.String()},
			)
		}
		entry.slot.Answer(response, nil)
		return true
	})
	return len(c.entries) > 0
}

// pendingInspectionCallEntry is one call of canvas_inspection waiting in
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
