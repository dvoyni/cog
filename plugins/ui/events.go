package ui

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
)

// ReactEvent is where a game acts on what happened in its interface, published
// inside each metronome.UpdateEvent before DeclareEvent, with its beat. A handler
// schedules its tasks after Ready and returns ex.Join(in, own), with no ordering
// among the handlers. What is joined so has ended before any declaring starts, so
// what it changes is declared in the same update. What is not joined is not waited
// for.
type ReactEvent struct {
	metronome.Beat
	// Ready is the job that applied the update's input.
	Ready kernel.JobHandle
}

// DeclareEvent is where a game declares its interface, published inside each
// metronome.UpdateEvent once everything joined to ReactEvent has ended, with its
// beat. A handler schedules its declaring tasks, each taking a Tree, after Ready
// and returns ex.Join(in, own), with no ordering among the handlers, so declarers
// run beside each other: one scheduled after in waits for those of the handlers
// before it, and one scheduled after neither may run too early. ui lays out once
// all of them have ended. What is not joined is not waited for: a root it adds once
// layout has begun is refused, and reported as ReportKindDeclaredOutsideEvent.
type DeclareEvent struct {
	metronome.Beat
	// Ready is the job that opens the trees for declaring, which everything
	// joined to ReactEvent has ended by.
	Ready kernel.JobHandle
}

// InspectedEvent delivers the inspection Inspector.RequestInspection asked for, published
// once canvas has delivered its own inspection of the frame of Beat, the frame inspected.
// A handler reads it with Inspector.ReadInspection in tasks it joins into the out
// dependency it returns; after that, it is gone, and a request asks for another.
type InspectedEvent struct {
	Beat metronome.Beat
}

// inspectionDeliveryEvent carries the inspection of the frame of beat, once canvas's is
// in it, from the job that matched them to ui's handler, which publishes it as
// InspectedEvent in its own batch, to drop the inspection after.
type inspectionDeliveryEvent struct {
	beat metronome.Beat
}

// inspectionCallEvent arms a call of ui_inspection, published by its body, for ui's
// handler to schedule the task keeping the call's slot and asking for the next frame's
// inspection.
type inspectionCallEvent struct {
	slot inspectionSlot
}
