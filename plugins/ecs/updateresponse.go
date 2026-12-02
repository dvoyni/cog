package ecs

import (
	"cmp"
	"fmt"
	"reflect"
	"slices"
	"strings"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// updateRequest is what an agent sends ecs_update: the entity and its world,
// the components to set, each with its value, and the components to remove.
type updateRequest struct {
	// World names the world as worldList.find takes it, empty for a game of
	// one world.
	World string `json:"world,omitempty" jsonschema:"the world as ecs_world names it; leave it out when the game has one world"`
	// Entity is the entity as parseEntity reads it.
	Entity string `json:"entity" jsonschema:"the entity as 7v2 or Entity(7v2) or its decimal handle: any form a log or an earlier answer gave"`
	// Set maps each component's name to its value, in the form ecs_entity
	// answers one, merged into the one the entity holds or added over zero.
	Set map[ComponentName]any `json:"set,omitempty" jsonschema:"component name to value: a component the entity holds takes the fields given and keeps the rest, and one it lacks is added with the fields given and the rest zero"`
	// Remove names the components to take away.
	Remove []ComponentName `json:"remove,omitempty" jsonschema:"component names to take away from the entity"`
}

// UnmarshalJSON decodes the request keeping every number exact, as
// spawnRequest's does.
func (r *updateRequest) UnmarshalJSON(data []byte) error {
	type plain updateRequest
	return unmarshalExactly(data, (*plain)(r))
}

// updateResponse is ecs_update's answer: what the update did to each
// component it named.
type updateResponse struct {
	// World is the world's name.
	World string `json:"world" jsonschema:"the world the entity is in"`
	// Entity is the entity as formatEntity writes it.
	Entity string `json:"entity" jsonschema:"the entity, as 7v2: its index and its generation"`
	// Components is one outcome for each component named, sorted by name.
	Components []componentOutcomeEntry `json:"components" jsonschema:"what the update did to each component it named, sorted by name"`
}

// componentOutcomeEntry is what an update did to one component it named.
type componentOutcomeEntry struct {
	Name    ComponentName    `json:"name"`
	Outcome componentOutcome `json:"outcome" jsonschema:"added, changed, unchanged (the value given is the value it had, so nothing was written), removed, or absent (removed, but the entity did not hold it)"`
}

// makeUpdateResponse sets and removes the components request names on its
// entity in world W, and answers each one's outcome. It runs under W's
// barrier. It is all or nothing: every name is resolved and every value
// decoded before anything is applied. A malformed entity, NoEntity and one
// not alive are refused as Unavailable, as ecs_entity refuses them; so are,
// together, a name the world does not have, a value refused, one component
// named twice in remove or in both set and remove, and an update naming
// nothing. A refused update changes nothing.
func makeUpdateResponse[W WorldID](world World[W], request updateRequest) (updateResponse, error) {
	worldName := reflect.TypeFor[W]().Name()
	e, err := world.world.parseLiveEntity(request.Entity)
	if err != nil {
		return updateResponse{}, err
	}
	if len(request.Set) == 0 && len(request.Remove) == 0 {
		return updateResponse{}, capability.Unavailable{Reason: fmt.Sprintf("an update names at least one component to set or remove; the components of world %s are %s",
			worldName, world.world.joinComponentNames())}
	}
	writes, refusals := stageComponentWrites(world, e, request.Set)
	removed := make([]ComponentInfo, 0, len(request.Remove))
	for i, name := range request.Remove {
		s, err := world.world.findStore(name)
		_, set := request.Set[name]
		switch {
		case err != nil:
			refusals = append(refusals, err.Error())
		case slices.Contains(request.Remove[:i], name):
			refusals = append(refusals, fmt.Sprintf("%s is named twice in remove: name it once", name))
		case set:
			refusals = append(refusals, fmt.Sprintf("%s is named in both set and remove: name it once", name))
		default:
			removed = append(removed, s.component)
		}
	}
	if len(refusals) > 0 {
		return updateResponse{}, capability.Unavailable{Reason: "nothing was applied: " + strings.Join(refusals, "; ")}
	}
	response := updateResponse{World: worldName, Entity: formatEntity(e), Components: make([]componentOutcomeEntry, 0, len(writes)+len(removed))}
	wrote := false
	for _, write := range writes {
		if write.outcome != componentOutcomeUnchanged {
			world.AddRaw(e, write.component.ID, write.value)
			wrote = true
		}
		response.Components = append(response.Components, componentOutcomeEntry{Name: write.component.Name, Outcome: write.outcome})
	}
	for _, component := range removed {
		outcome := componentOutcomeAbsent
		if world.RemoveRaw(e, component.ID) {
			outcome = componentOutcomeRemoved
			wrote = true
		}
		response.Components = append(response.Components, componentOutcomeEntry{Name: component.Name, Outcome: outcome})
	}
	slices.SortFunc(response.Components, func(a, b componentOutcomeEntry) int { return cmp.Compare(a.Name, b.Name) })
	if wrote {
		world.world.agentWrites++
	}
	return response, nil
}
