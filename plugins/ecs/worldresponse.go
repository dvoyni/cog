package ecs

import (
	"cmp"
	"reflect"
	"slices"
)

// worldRequest is what an agent sends ecs_world: nothing, since every world's
// census comes back whole.
type worldRequest struct{}

// worldResponse is ecs_world's answer: the census of every world.
type worldResponse struct {
	// Worlds is every world's census, in the order the worlds were
	// registered. It is never nil, so a game of no world answers an empty
	// list.
	Worlds []worldCensusEntry `json:"worlds" jsonschema:"every world of the game, in the order it registered them"`
}

// worldCensusEntry is one world's census in worldResponse, taken under its
// barrier.
type worldCensusEntry struct {
	// World is the world's name, its ID type's short name.
	World string `json:"world" jsonschema:"the world's name, which the other ecs tools take as world"`
	// Entities is how many entities are alive.
	Entities int `json:"entities" jsonschema:"how many entities are alive"`
	// FreeIndices is how many indices wait on the free list to be handed out
	// again.
	FreeIndices int `json:"freeIndices" jsonschema:"how many indices wait on the free list for reuse"`
	// IndexSpace is how many indices have ever been handed out or placed.
	IndexSpace int `json:"indexSpace" jsonschema:"every index ever allocated, alive or not"`
	// AgentWrites is how many calls of an agent's write capabilities changed
	// the world.
	AgentWrites uint64 `json:"agentWrites" jsonschema:"how many ecs_spawn, ecs_despawn and ecs_update calls have changed the world since the game started; not zero means this run is not the one the game alone would have made"`
	// Components is every component registered in the world, sorted by name.
	Components []componentPopulationEntry `json:"components" jsonschema:"every component registered in the world, by name, with how many entities hold it"`
}

// componentPopulationEntry is one component of a world's census.
type componentPopulationEntry struct {
	// Name is the component's ComponentName.
	Name ComponentName `json:"name" jsonschema:"the component's name, which the other ecs tools take"`
	// Population is how many entities hold it.
	Population int `json:"population" jsonschema:"how many entities hold it"`
}

// makeWorldCensusEntry answers world W's census. It runs under W's barrier,
// and shares no memory with the world.
func makeWorldCensusEntry[W WorldID](world *worldResource[W]) worldCensusEntry {
	census := worldCensusEntry{
		World:       reflect.TypeFor[W]().Name(),
		AgentWrites: world.agentWrites,
		Components:  make([]componentPopulationEntry, len(world.stores)),
	}
	census.Entities, census.FreeIndices, census.IndexSpace = world.entities.countIndices()
	for i, s := range world.stores {
		census.Components[i] = componentPopulationEntry{Name: s.component.Name, Population: s.len()}
	}
	slices.SortFunc(census.Components, func(a, b componentPopulationEntry) int { return cmp.Compare(a.Name, b.Name) })
	return census
}
