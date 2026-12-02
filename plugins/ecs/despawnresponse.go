package ecs

import (
	"reflect"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// despawnRequest is what an agent sends ecs_despawn: the entity and its
// world.
type despawnRequest struct {
	// World names the world as worldList.find takes it, empty for a game of
	// one world.
	World string `json:"world,omitempty" jsonschema:"the world as ecs_world names it; leave it out when the game has one world"`
	// Entity is the entity as parseEntity reads it.
	Entity string `json:"entity" jsonschema:"the entity as 7v2 or Entity(7v2) or its decimal handle: any form a log or an earlier answer gave"`
}

// despawnResponse is ecs_despawn's answer: whether the entity was alive to
// despawn.
type despawnResponse struct {
	// World is the world's name.
	World string `json:"world" jsonschema:"the world the entity was in"`
	// Entity is the entity as formatEntity writes it.
	Entity string `json:"entity" jsonschema:"the entity, as 7v2: its index and its generation"`
	// WasAlive is false when the entity had already gone, and nothing was
	// despawned.
	WasAlive bool `json:"wasAlive" jsonschema:"false when the entity was already gone, so nothing was despawned"`
}

// makeDespawnResponse despawns the entity request names in world W, with
// every component it holds, and answers whether it was alive. It runs under
// W's barrier. An entity already gone is answered, not refused, so a cleanup
// an agent repeats does no harm; a malformed entity and NoEntity are refused
// as Unavailable.
func makeDespawnResponse[W WorldID](world World[W], request despawnRequest) (despawnResponse, error) {
	e, err := parseEntity(request.Entity)
	if err != nil {
		return despawnResponse{}, capability.Unavailable{Reason: err.Error()}
	}
	response := despawnResponse{World: reflect.TypeFor[W]().Name(), Entity: formatEntity(e), WasAlive: world.Despawn(e)}
	if response.WasAlive {
		world.world.agentWrites++
	}
	return response, nil
}
