package ecs

import (
	"cmp"
	"fmt"
	"reflect"
	"slices"
	"strings"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// spawnRequest is what an agent sends ecs_spawn: the world, and the
// components the new entity holds, each with its value.
type spawnRequest struct {
	// World names the world as worldList.find takes it, empty for a game of
	// one world.
	World string `json:"world,omitempty" jsonschema:"the world as ecs_world names it; leave it out when the game has one world"`
	// Components maps each component's name to its value, in the form
	// ecs_entity answers one.
	Components map[ComponentName]any `json:"components,omitempty" jsonschema:"component name, as ecs_world lists it, to its value as ecs_entity shows one, a field left out zero; give none for a bare entity"`
}

// UnmarshalJSON decodes the request keeping every number exact, as
// ecs_entity answers them, so an entity's handle past 2^53 reaches its field
// unrounded.
func (r *spawnRequest) UnmarshalJSON(data []byte) error {
	type plain spawnRequest
	return unmarshalExactly(data, (*plain)(r))
}

// spawnResponse is ecs_spawn's answer: the entity spawned.
type spawnResponse struct {
	// World is the world's name.
	World string `json:"world" jsonschema:"the world the entity was spawned in"`
	// Entity is the new entity as formatEntity writes it.
	Entity string `json:"entity" jsonschema:"the new entity, as 7v2: its index and its generation"`
}

// makeSpawnResponse spawns the entity request asks for in world W and answers
// it. It runs under W's barrier. It is all or nothing: every name is resolved
// and every value decoded before the entity is spawned, holding them all,
// observed as one spawn. A name the world does not have and a value refused
// are refused together as Unavailable, and so is a spawn in a world whose
// allocation range is used up; a refused spawn changes nothing.
func makeSpawnResponse[W WorldID](world World[W], request spawnRequest) (spawnResponse, error) {
	worldName := reflect.TypeFor[W]().Name()
	writes, refusals := stageComponentWrites(world, NoEntity, request.Components)
	if len(refusals) > 0 {
		return spawnResponse{}, capability.Unavailable{Reason: "nothing was applied: " + strings.Join(refusals, "; ")}
	}
	slices.SortFunc(writes, func(a, b componentWrite) int { return cmp.Compare(a.component.ID, b.component.ID) })
	var mask W
	var values []byte
	for _, write := range writes {
		maskSet(&mask, write.component.ID)
		values = append(values, write.value...)
	}
	e := world.SpawnRaw(mask, values)
	if e == NoEntity {
		return spawnResponse{}, capability.Unavailable{Reason: fmt.Sprintf("world %s has used up its allocation range: nothing was spawned", worldName)}
	}
	world.world.agentWrites++
	return spawnResponse{World: worldName, Entity: formatEntity(e)}, nil
}
