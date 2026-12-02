package ecs

import (
	"context"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldCapabilityName and entityCapabilityName are the names ecs binds its
// capabilities under, which the broker prefixes with ecs's: the agent calls
// ecs_world and ecs_entity.
const (
	worldCapabilityName  = "world"
	entityCapabilityName = "entity"
)

// lookCost is what every look of ecs's costs the game, said in each one's
// description, since an agent that loops one in a busy game slows the very
// game it watches.
const lookCost = "It changes nothing, needs no tick and works while the game is paused, so do not step the " +
	"game just to look. A world is read under its barrier: the call waits for the systems of that world " +
	"running now, and holds up the ones queued behind it until it has read it, while other worlds run on."

// worldDescription is the prose an agent reads of ecs_world.
const worldDescription = "The game's ECS worlds at a glance, one entry for each: its name; how many " +
	"entities are alive (`entities`); how many indices wait on the free list for reuse (`freeIndices`); " +
	"every index ever allocated (`indexSpace`); how many `ecs_spawn`, `ecs_despawn` and `ecs_update` " +
	"calls have changed it since the game started (`agentWrites`); and every component registered in it, " +
	"by name, with how many entities hold it. A free list or an index space that keeps growing is churn " +
	"or a leak, and an `agentWrites` other than 0 means this run is not the one the game alone would have " +
	"made. Call this first: the world and component names it lists are how the other ecs tools name " +
	"them.\n\n" + lookCost

// entityDescription is the prose an agent reads of ecs_entity.
const entityDescription = "One entity of a world and every component it holds, sorted by name, each " +
	"with its value. Give the entity in whatever form a log or an earlier answer printed it: `7v2`, its " +
	"index 7 and generation 2, `Entity(7v2)` or its decimal handle. Give `world` as `ecs_world` names it, " +
	"or leave it out when the game has one world. Give `components` to see only those; a named component " +
	"the entity does not hold is left out. A refused entity is not alive: it was despawned, and when its " +
	"index was reused the refusal names the entity that holds it now, so stop reasoning about the one " +
	"you asked for.\n\n" +
	"Values are each component's exported fields as JSON, as a save writes them. An entity a component " +
	"holds is its decimal handle, which you can give back to `ecs_entity`, and a ref is its decimal " +
	"handle too. Unexported fields are not shown, so a tag, or a component whose fields are all " +
	"unexported, shows as `{}`: a missing field is not a zero one. A component with an `error` instead " +
	"of a value could not be encoded, and the error says why.\n\n" + lookCost

// agentCapabilities is the bodies of the capabilities ecs offers an agent,
// each a capability.Func: it finds the world a call names in the plugin's
// list, publishes the world's event with the call's slot, and waits for the
// world's task to answer it. It touches no resource.
type agentCapabilities struct {
	plugin *Plugin
}

// answerWorld is ecs_world's body: the census of every world, taken under
// each world's barrier in turn, never two at once.
func (c agentCapabilities) answerWorld(ctx context.Context, k *kernel.Kernel, request worldRequest) (worldResponse, error) {
	response := worldResponse{Worlds: make([]worldCensusEntry, 0, len(c.plugin.worlds.entries))}
	for _, world := range c.plugin.worlds.entries {
		slot := capability.MakeSlot[worldRequest, worldCensusEntry](request)
		census, err := world.call(ctx, k, worldCall{census: slot}, slot)
		if err != nil {
			return worldResponse{}, err
		}
		response.Worlds = append(response.Worlds, census)
	}
	return response, nil
}

// answerEntity is ecs_entity's body: the entity of the world the request
// names, read under that world's barrier.
func (c agentCapabilities) answerEntity(ctx context.Context, k *kernel.Kernel, request entityRequest) (entityResponse, error) {
	world, err := c.plugin.worlds.find(request.World)
	if err != nil {
		return entityResponse{}, err
	}
	slot := capability.MakeSlot[entityRequest, entityResponse](request)
	return world.call(ctx, k, worldCall{entity: slot}, slot)
}
