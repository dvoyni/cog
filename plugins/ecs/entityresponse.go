package ecs

import (
	"bytes"
	"cmp"
	"encoding/json"
	"fmt"
	"reflect"
	"slices"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// entityRequest is what an agent sends ecs_entity: the entity, its world, and
// the components to answer of it.
type entityRequest struct {
	// World names the world as worldList.find takes it, empty for a game of
	// one world.
	World string `json:"world,omitempty" jsonschema:"the world as ecs_world names it; leave it out when the game has one world"`
	// Entity is the entity as parseEntity reads it.
	Entity string `json:"entity" jsonschema:"the entity as 7v2 or Entity(7v2) or its decimal handle: any form a log or an earlier answer gave"`
	// Components, when given, are the only components answered.
	Components []ComponentName `json:"components,omitempty" jsonschema:"only these components, named as ecs_world lists them; a named component the entity does not hold is left out. Omit for every component it holds"`
}

// entityResponse is ecs_entity's answer: one entity and the components it
// holds, with their values.
type entityResponse struct {
	// World is the world's name.
	World string `json:"world" jsonschema:"the world the entity is in"`
	// Entity is the entity as formatEntity writes it.
	Entity string `json:"entity" jsonschema:"the entity, as 7v2: its index and its generation"`
	// Components is every component the entity holds, or those of them the
	// request named, sorted by name. It is never nil, so an entity holding
	// none answers an empty list.
	Components []componentValueEntry `json:"components" jsonschema:"the components it holds, sorted by name"`
}

// componentValueEntry is one component of an entity and its value, decoded
// from JSON into plain maps, slices, strings, json.Number and bools, so it
// shares no memory with the store and keeps every number exact.
type componentValueEntry struct {
	Name ComponentName `json:"name"`
	// Value is the component as marshalComponent writes it, nil when Error
	// is set.
	Value any `json:"value" jsonschema:"the component's exported fields as JSON, as a save writes them; unexported fields are not shown, and it is null when error is set"`
	// Error says why the value could not be encoded, such as a NaN it holds.
	Error string `json:"error,omitempty" jsonschema:"present when the value could not be encoded as JSON, saying why"`
}

// makeComponentValueEntry answers e's component of store s and its value,
// read in place under the barrier and decoded back from JSON, or the error
// that kept it from being encoded. e must hold the component, or it panics.
func makeComponentValueEntry(s *storeResource, e Entity) componentValueEntry {
	value := s.get(e)
	if value == nil {
		panic(fmt.Sprintf("ecs: %s does not hold component %s", formatEntity(e), s.component.Name))
	}
	entry := componentValueEntry{Name: s.component.Name}
	encoded, err := marshalComponent(s.component, value)
	if err == nil {
		decoder := json.NewDecoder(bytes.NewReader(encoded))
		decoder.UseNumber()
		err = decoder.Decode(&entry.Value)
	}
	if err != nil {
		entry.Value = nil
		entry.Error = err.Error()
	}
	return entry
}

// makeEntityResponse answers request, an ecs_entity request of world W. It
// runs under W's barrier, and shares no memory with the world. A malformed
// entity, NoEntity, an entity not alive and a component name the world does
// not have are refused as Unavailable: a dead entity's refusal names the
// entity holding its index now, if one does, and an unknown name's every name
// the world has.
func makeEntityResponse[W WorldID](world *worldResource[W], request entityRequest) (entityResponse, error) {
	worldName := reflect.TypeFor[W]().Name()
	e, err := parseEntity(request.Entity)
	if err != nil {
		return entityResponse{}, capability.Unavailable{Reason: err.Error()}
	}
	mask, alive := world.entities.mask(e)
	if !alive {
		reason := fmt.Sprintf("%s is not alive in world %s", formatEntity(e), worldName)
		if holder, held := world.entities.liveAt(e.index()); held {
			reason += fmt.Sprintf("; index %d now holds %s", e.index(), formatEntity(holder))
		}
		return entityResponse{}, capability.Unavailable{Reason: reason}
	}
	if _, err := world.findStores(request.Components); err != nil {
		return entityResponse{}, err
	}
	response := entityResponse{World: worldName, Entity: formatEntity(e), Components: []componentValueEntry{}}
	for id := range maskIDs(&mask) {
		s := world.stores[id]
		if len(request.Components) != 0 && !slices.Contains(request.Components, s.component.Name) {
			continue
		}
		response.Components = append(response.Components, makeComponentValueEntry(s, e))
	}
	slices.SortFunc(response.Components, func(a, b componentValueEntry) int { return cmp.Compare(a.Name, b.Name) })
	return response, nil
}
