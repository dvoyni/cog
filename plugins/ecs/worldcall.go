package ecs

import "github.com/dvoyni/cog/plugins/mcp/capability"

// worldCall is one call of an agent's capability on one world, as it crosses
// the kernel: the slot of the capability called is set, and every other is
// the zero slot, which no call is given.
type worldCall struct {
	census  capability.Slot[worldRequest, worldCensusEntry]
	entity  capability.Slot[entityRequest, entityResponse]
	query   capability.Slot[queryRequest, queryResponse]
	spawn   capability.Slot[spawnRequest, spawnResponse]
	despawn capability.Slot[despawnRequest, despawnResponse]
	update  capability.Slot[updateRequest, updateResponse]
}

// worldCallEvent is world W's private event, which a capability's body
// publishes to call on W: W's handler schedules the task of the capability
// called, which answers its slot under W's barrier.
type worldCallEvent[W WorldID] struct {
	call worldCall
}
