package ecs

import (
	"cmp"
	"fmt"
	"reflect"
	"slices"

	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// defaultQueryLimit is how many matches ecs_query answers when its request
// gives no limit, and maxQueryLimit the most a request may give. Together
// they bound how many values a call encodes while it holds the barrier.
const (
	defaultQueryLimit = 50
	maxQueryLimit     = 500
)

// queryRequest is what an agent sends ecs_query: the components an entity
// must hold every one of, its world, and how many matches to answer.
type queryRequest struct {
	// World names the world as worldList.find takes it, empty for a game of
	// one world.
	World string `json:"world,omitempty" jsonschema:"the world as ecs_world names it; leave it out when the game has one world"`
	// Components are the components an entity must hold every one of.
	Components []ComponentName `json:"components" jsonschema:"component names as ecs_world lists them; an entity must hold every one"`
	// Limit is how many matches to answer: 0 is defaultQueryLimit, and below
	// 0 or above maxQueryLimit is refused.
	Limit int `json:"limit,omitempty" jsonschema:"how many matching entities to answer: omit or 0 for 50; at most 500"`
}

// queryResponse is ecs_query's answer: the first matches in index order, and
// how many matched.
type queryResponse struct {
	// World is the world's name.
	World string `json:"world" jsonschema:"the world queried"`
	// Total is how many live entities matched, answered or not.
	Total int `json:"total" jsonschema:"how many entities matched in all, including those not answered"`
	// Truncated is whether fewer entities were answered than matched.
	Truncated bool `json:"truncated" jsonschema:"true when fewer entities were answered than matched: the list is not the whole answer"`
	// Entities is the first matches, as many as the limit, in index order. It
	// is never nil, so a query nothing matches answers an empty list.
	Entities []queryMatchEntry `json:"entities" jsonschema:"the first matches, in ascending index order, each with only the named components"`
}

// makeQueryResponse answers request, an ecs_query request of world W. It
// walks the live entities in index order, comparing each one's component
// mask, and encodes the values of the first limit matches. It runs under W's
// barrier, and shares no memory with the world. A limit out of range, no
// component name and a name the world does not have are refused as
// Unavailable, the last two listing every name the world has.
func makeQueryResponse[W WorldID](world *worldResource[W], request queryRequest) (queryResponse, error) {
	worldName := reflect.TypeFor[W]().Name()
	limit := cmp.Or(request.Limit, defaultQueryLimit)
	if limit < 0 || limit > maxQueryLimit {
		return queryResponse{}, capability.Unavailable{Reason: fmt.Sprintf("limit %d is out of range: give 1 to %d, or 0 for %d", request.Limit, maxQueryLimit, defaultQueryLimit)}
	}
	if len(request.Components) == 0 {
		return queryResponse{}, capability.Unavailable{Reason: fmt.Sprintf("a query names at least one component; the components of world %s are %s", worldName, world.joinComponentNames())}
	}
	stores, err := world.findStores(request.Components)
	if err != nil {
		return queryResponse{}, err
	}
	slices.SortFunc(stores, func(a, b *storeResource) int { return cmp.Compare(a.component.Name, b.component.Name) })
	stores = slices.Compact(stores)
	var wantedMask W
	for _, s := range stores {
		maskSet(&wantedMask, s.component.ID)
	}
	response := queryResponse{World: worldName, Entities: []queryMatchEntry{}}
	for e, slot := range world.entities.live() {
		if !maskContains(&slot.componentMask, &wantedMask) {
			continue
		}
		response.Total++
		if len(response.Entities) == limit {
			continue
		}
		match := queryMatchEntry{Entity: formatEntity(e), Components: make([]componentValueEntry, len(stores))}
		for i, s := range stores {
			match.Components[i] = makeComponentValueEntry(s, e)
		}
		response.Entities = append(response.Entities, match)
	}
	response.Truncated = len(response.Entities) < response.Total
	return response, nil
}

// queryMatchEntry is one entity a query matched and the named components'
// values it holds.
type queryMatchEntry struct {
	// Entity is the entity as formatEntity writes it.
	Entity string `json:"entity" jsonschema:"the entity, as 7v2: its index and its generation"`
	// Components is each named component, sorted by name.
	Components []componentValueEntry `json:"components" jsonschema:"the named components, sorted by name"`
}
