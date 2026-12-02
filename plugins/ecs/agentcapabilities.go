package ecs

import (
	"context"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// worldCapabilityName and the others are the names ecs binds its
// capabilities under, which the broker prefixes with ecs's: the agent calls
// ecs_world, ecs_entity, ecs_query, ecs_spawn, ecs_despawn and ecs_update.
const (
	worldCapabilityName   = "world"
	entityCapabilityName  = "entity"
	queryCapabilityName   = "query"
	spawnCapabilityName   = "spawn"
	despawnCapabilityName = "despawn"
	updateCapabilityName  = "update"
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

// queryDescription is the prose an agent reads of ecs_query.
const queryDescription = "The entities of a world that hold every one of the named components, in " +
	"ascending index order, each with the values of only those components, sorted by name: call " +
	"`ecs_entity` for the rest of one. Name components as `ecs_world` lists them, and give `world` as it " +
	"names it, or leave it out when the game has one world; values are as `ecs_entity` describes them. At " +
	"most `limit` entities come back: 50 when you give none, and never more than 500. `total` is how many " +
	"matched and `truncated` is true when you were shown fewer, so never read a truncated answer as the " +
	"whole world.\n\n" + lookCost + " A query walks every live entity of its world, so it holds the world " +
	"longer the more entities it has and the more it answers: keep `limit` small in a busy game, and do " +
	"not loop it every tick."

// writeCost is what every write of ecs's does to the game and costs it, said
// in each one's description.
const writeCost = "This changes the game. A world is written under its barrier, between systems and never " +
	"inside one's run: the call waits for the systems of that world running now, and holds up the ones " +
	"queued behind it until it has written, while other worlds run on. It needs no tick and works while " +
	"the game is paused; the next system to run sees it. A run you have written to is not the run the " +
	"game alone would make: `ecs_world` counts your writes as `agentWrites`, so keep the calls you made " +
	"if the run must be made again."

// writeAtomicity is how every write of ecs's that takes values refuses one
// it cannot apply, said in each one's description.
const writeAtomicity = "All or nothing: an unknown name, a value that does not fit its component or a " +
	"field it does not have refuses the whole call, naming every entry that failed, and nothing is " +
	"applied. Observers in the game see the write as the same act from a system: a spawn, an addition, " +
	"a change or a removal."

// spawnDescription is the prose an agent reads of ecs_spawn.
const spawnDescription = "Spawns one entity holding the named components, and answers it as `7v2`. Give " +
	"`components` as component name, as `ecs_world` lists it, to value, in the shape `ecs_entity` shows " +
	"one: a field you leave out is zero, and `{}` is a tag or an all-zero value. Give none for a bare " +
	"entity. An entity a component holds, and a ref, is its decimal handle. A field that is unexported " +
	"cannot be named, and is zero. Give `world` as `ecs_world` names it, or leave it out when the game has " +
	"one world. A world whose allocation range is used up refuses the spawn.\n\n" + writeAtomicity + "\n\n" +
	writeCost

// despawnDescription is the prose an agent reads of ecs_despawn.
const despawnDescription = "Despawns one entity, given in any form `ecs_entity` takes, with every " +
	"component it holds. `wasAlive` is false when it had already gone, and then nothing happened: that is " +
	"not an error, so a cleanup you repeat does no harm. Give `world` as `ecs_world` names it, or leave it " +
	"out when the game has one world. Observers in the game see a despawn as they would from a system.\n\n" +
	writeCost

// updateDescription is the prose an agent reads of ecs_update.
const updateDescription = "Changes one entity's components, given in any form `ecs_entity` takes. `set` " +
	"maps component name to value: a component the entity holds takes the fields you give and keeps every " +
	"other, so `{\"HP\": 0}` zeroes one field, and one it lacks is added, with the fields you leave out " +
	"zero. `remove` lists components to take away. Naming one component in both `set` and `remove`, or " +
	"twice in `remove`, is refused, and so is an update naming nothing. Give `world` as `ecs_world` names " +
	"it, or leave it out when the game has one world. A refused entity is not alive, as `ecs_entity` " +
	"refuses it.\n\n" +
	"The answer gives each named component's outcome, sorted by name: `added`; `changed`; `unchanged`, " +
	"when the value you gave is the value it had, so nothing was written, which a value read with " +
	"`ecs_entity` and sent back unedited always is; `removed`; or `absent`, when the entity did not hold " +
	"it to remove, which is not an error.\n\n" +
	"Values take the shape `ecs_entity` shows, an entity or a ref as its decimal handle. A field that is " +
	"unexported cannot be named: it keeps its value on a change and is zero on an add.\n\n" +
	writeAtomicity + "\n\n" + writeCost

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

// answerQuery is ecs_query's body: the matches in the world the request
// names, found under that world's barrier.
func (c agentCapabilities) answerQuery(ctx context.Context, k *kernel.Kernel, request queryRequest) (queryResponse, error) {
	world, err := c.plugin.worlds.find(request.World)
	if err != nil {
		return queryResponse{}, err
	}
	slot := capability.MakeSlot[queryRequest, queryResponse](request)
	return world.call(ctx, k, worldCall{query: slot}, slot)
}

// answerSpawn is ecs_spawn's body: the entity spawned in the world the
// request names, under its barrier.
func (c agentCapabilities) answerSpawn(ctx context.Context, k *kernel.Kernel, request spawnRequest) (spawnResponse, error) {
	world, err := c.plugin.worlds.find(request.World)
	if err != nil {
		return spawnResponse{}, err
	}
	slot := capability.MakeSlot[spawnRequest, spawnResponse](request)
	return world.call(ctx, k, worldCall{spawn: slot}, slot)
}

// answerDespawn is ecs_despawn's body: the entity despawned in the world the
// request names, under its barrier.
func (c agentCapabilities) answerDespawn(ctx context.Context, k *kernel.Kernel, request despawnRequest) (despawnResponse, error) {
	world, err := c.plugin.worlds.find(request.World)
	if err != nil {
		return despawnResponse{}, err
	}
	slot := capability.MakeSlot[despawnRequest, despawnResponse](request)
	return world.call(ctx, k, worldCall{despawn: slot}, slot)
}

// answerUpdate is ecs_update's body: the entity of the world the request
// names updated, under its barrier.
func (c agentCapabilities) answerUpdate(ctx context.Context, k *kernel.Kernel, request updateRequest) (updateResponse, error) {
	world, err := c.plugin.worlds.find(request.World)
	if err != nil {
		return updateResponse{}, err
	}
	slot := capability.MakeSlot[updateRequest, updateResponse](request)
	return world.call(ctx, k, worldCall{update: slot}, slot)
}
