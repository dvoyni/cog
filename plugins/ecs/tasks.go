package ecs

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldCallTasks is world W's tasks answering an agent's capabilities, which
// the handler of W's worldCallEvent schedules.
type worldCallTasks[W WorldID] struct {
	census *kernel.Task[capability.Slot[worldRequest, worldCensusEntry], kernel.NoResult]
	entity *kernel.Task[capability.Slot[entityRequest, entityResponse], kernel.NoResult]
	query  *kernel.Task[capability.Slot[queryRequest, queryResponse], kernel.NoResult]
}

// schedule is the handler of W's worldCallEvent: it schedules the task of the
// capability called on its slot.
func (t worldCallTasks[W]) schedule(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event worldCallEvent[W]) (worldCallEvent[W], kernel.JobHandle) {
	switch call := event.call; {
	case call.census != capability.Slot[worldRequest, worldCensusEntry]{}:
		return event, ex.Schedule(t.census, call.census, in).Handle()
	case call.entity != capability.Slot[entityRequest, entityResponse]{}:
		return event, ex.Schedule(t.entity, call.entity, in).Handle()
	case call.query != capability.Slot[queryRequest, queryResponse]{}:
		return event, ex.Schedule(t.query, call.query, in).Handle()
	}
	return event, in
}

// answerCensus answers ecs_world's census of world W, under its barrier.
func answerCensus[W WorldID](_ *kernel.Kernel, slot capability.Slot[worldRequest, worldCensusEntry], world World[W]) kernel.NoResult {
	if _, waiting := slot.Request(); waiting {
		slot.Answer(makeWorldCensusEntry(world.world), nil)
	}
	return kernel.NoResult{}
}

// answerEntity answers ecs_entity's request of world W, under its barrier.
func answerEntity[W WorldID](_ *kernel.Kernel, slot capability.Slot[entityRequest, entityResponse], world World[W]) kernel.NoResult {
	if request, waiting := slot.Request(); waiting {
		slot.Answer(makeEntityResponse(world.world, request))
	}
	return kernel.NoResult{}
}

// answerQuery answers ecs_query's request of world W, under its barrier.
func answerQuery[W WorldID](_ *kernel.Kernel, slot capability.Slot[queryRequest, queryResponse], world World[W]) kernel.NoResult {
	if request, waiting := slot.Request(); waiting {
		slot.Answer(makeQueryResponse(world.world, request))
	}
	return kernel.NoResult{}
}
