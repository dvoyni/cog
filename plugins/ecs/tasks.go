package ecs

import (
	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldCallTasks is world W's tasks answering an agent's capabilities, which
// the handler of W's worldCallEvent schedules.
type worldCallTasks[W WorldID] struct {
	census  *kernel.Task[capability.Slot[worldRequest, worldCensusEntry], kernel.NoResult]
	entity  *kernel.Task[capability.Slot[entityRequest, entityResponse], kernel.NoResult]
	query   *kernel.Task[capability.Slot[queryRequest, queryResponse], kernel.NoResult]
	spawn   *kernel.Task[capability.Slot[spawnRequest, spawnResponse], kernel.NoResult]
	despawn *kernel.Task[capability.Slot[despawnRequest, despawnResponse], kernel.NoResult]
	update  *kernel.Task[capability.Slot[updateRequest, updateResponse], kernel.NoResult]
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
	case call.spawn != capability.Slot[spawnRequest, spawnResponse]{}:
		return event, ex.Schedule(t.spawn, call.spawn, in).Handle()
	case call.despawn != capability.Slot[despawnRequest, despawnResponse]{}:
		return event, ex.Schedule(t.despawn, call.despawn, in).Handle()
	case call.update != capability.Slot[updateRequest, updateResponse]{}:
		return event, ex.Schedule(t.update, call.update, in).Handle()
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

// answerSpawn answers ecs_spawn's request of world W, under its barrier.
func answerSpawn[W WorldID](_ *kernel.Kernel, slot capability.Slot[spawnRequest, spawnResponse], world World[W]) kernel.NoResult {
	if request, waiting := slot.Request(); waiting {
		slot.Answer(makeSpawnResponse(world, request))
	}
	return kernel.NoResult{}
}

// answerDespawn answers ecs_despawn's request of world W, under its barrier.
func answerDespawn[W WorldID](_ *kernel.Kernel, slot capability.Slot[despawnRequest, despawnResponse], world World[W]) kernel.NoResult {
	if request, waiting := slot.Request(); waiting {
		slot.Answer(makeDespawnResponse(world, request))
	}
	return kernel.NoResult{}
}

// answerUpdate answers ecs_update's request of world W, under its barrier.
func answerUpdate[W WorldID](_ *kernel.Kernel, slot capability.Slot[updateRequest, updateResponse], world World[W]) kernel.NoResult {
	if request, waiting := slot.Request(); waiting {
		slot.Answer(makeUpdateResponse(world, request))
	}
	return kernel.NoResult{}
}
