package ui

import (
	"slices"

	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/render"
)

// inspectionSlot is the slot of a call of ui_inspection.
type inspectionSlot = capability.Slot[InspectionRequest, capability.InspectionResponse]

// pendingInspectionCalls is the private resource of ui_inspection's calls waiting for
// their frame's inspection, each by its slot and the tick of the first frame whose
// inspection serves it. A call that gave up is dropped when another call arms, or when an
// inspection is delivered. It names no ID type, as a kernel lists one ui.
type pendingInspectionCalls struct {
	entries []pendingInspectionCallEntry
}

// add keeps slot's call until the inspection of a frame of firstTick or later is
// delivered, and drops the calls that gave up.
func (c *pendingInspectionCalls) add(slot inspectionSlot, firstTick uint64) {
	c.entries = slices.DeleteFunc(c.entries, pendingInspectionCallEntry.isGivenUp)
	c.entries = append(c.entries, pendingInspectionCallEntry{slot: slot, firstTick: firstTick})
}

// answer answers, with inspection's text, ui's layer, then canvas's and render's, each
// under its heading, and its beat, every call its frame serves, and drops them and the
// calls that gave up. It answers whether a call still waits, for a later frame. It writes
// the text only when it answers a call.
func (c *pendingInspectionCalls) answer[ID comparable](inspection Inspection[ID]) bool {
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
				capability.InspectionLayer{Plugin: canvas.PluginName, Text: inspection.Canvas.String()},
				capability.InspectionLayer{Plugin: render.PluginName, Text: inspection.Canvas.Render.String()},
			)
		}
		entry.slot.Answer(response, nil)
		return true
	})
	return len(c.entries) > 0
}

// pendingInspectionCallEntry is one call of ui_inspection waiting in
// pendingInspectionCalls: its slot, and the tick of the first frame whose inspection
// serves it.
type pendingInspectionCallEntry struct {
	slot      inspectionSlot
	firstTick uint64
}

// isGivenUp answers whether the entry's call has given up waiting.
func (e pendingInspectionCallEntry) isGivenUp() bool {
	_, waiting := e.slot.Request()
	return !waiting
}
