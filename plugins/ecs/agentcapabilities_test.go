package ecs

import (
	"bytes"
	"encoding/json"
	"errors"
	"fmt"
	"math"
	"reflect"
	"slices"
	"strconv"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
)

// sim is the second world of the capabilities' tests.
type sim [1]uint64

// holder is a component holding an entity, a ref and a field an agent cannot
// see.
type holder struct {
	Target Entity
	Name   Ref[string]
	Count  int32
	hidden int32
}

// reading is a component whose value may be one JSON cannot hold.
type reading struct{ Value float32 }

// callerPlugin stands in for mcp in ecs's tests: it makes a
// capability.Caller in Init, which declares mcp's socket so ecs binds its
// capabilities, and keeps the kernel in Start, for the test to call in.
type callerPlugin struct {
	caller *capability.Caller
	kernel *kernel.Kernel
}

func (*callerPlugin) Name() kernel.PluginName { return "agent" }

func (*callerPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *callerPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.caller = capability.NewCaller(configurator)
	return nil
}

func (p *callerPlugin) Start(k *kernel.Kernel) error {
	p.kernel = k
	return nil
}

func (*callerPlugin) Stop(*kernel.Kernel) error { return nil }

func (*callerPlugin) Destroy() error { return nil }

// socketPlugin declares mcp's socket in the broker's place and keeps it, so a
// test reads what ecs bound to it.
type socketPlugin struct {
	socket kernel.Socket[capability.Socket]
}

func (*socketPlugin) Name() kernel.PluginName { return "mcp" }

func (*socketPlugin) Dependencies() []kernel.PluginName { return nil }

func (p *socketPlugin) Init(configurator *kernel.Configurator, _ any) error {
	p.socket = configurator.DeclareSocket[capability.Socket](true)
	return nil
}

func (*socketPlugin) Start(*kernel.Kernel) error { return nil }

func (*socketPlugin) Stop(*kernel.Kernel) error { return nil }

func (*socketPlugin) Destroy() error { return nil }

// agentWorlds is a kernel of the ECS, the worlds game and sim, and an agent
// calling ecs's capabilities, with handles to set the worlds up between
// calls, while no job runs.
type agentWorlds struct {
	agent *callerPlugin
	game  World[game]
	sim   World[sim]
	names Refs[game, string]
	// positions observes game's positions, once a reset has started its
	// observation.
	positions DeltaQuery1[game, position]
}

// spawnAgentWorlds spawns an agentWorlds: game holds position, velocity,
// frozen, holder and reading, and refs of names; sim holds position, and has
// four indices to hand out.
func spawnAgentWorlds(t *testing.T) *agentWorlds {
	h := &agentWorlds{agent: &callerPlugin{}}
	s := kernel.NewSupervisor(nil)
	terminateAfter(t, s)
	_, err := s.Spawn(nil, 2, NewPlugin(), testPlugin{init: func(c *kernel.Configurator) {
		RegisterWorld[game](c, WorldOptions{LastIndex: 1<<20 - 1})
		RegisterComponent[game, position](c, "position")
		RegisterComponent[game, velocity](c, "velocity")
		RegisterComponent[game, frozen](c, "frozen")
		RegisterComponent[game, holder](c, "holder")
		RegisterComponent[game, reading](c, "reading")
		RegisterRefs[game, string](c, "names", RefsOptions{})
		RegisterWorld[sim](c, WorldOptions{LastIndex: 3})
		RegisterComponent[sim, position](c, "position")
		h.game = declare[World[game]](c)
		h.sim = declare[World[sim]](c)
		h.names = declare[Refs[game, string]](c)
		h.positions = declare[DeltaQuery1[game, position]](c)
	}}, h.agent)
	if err != nil {
		t.Fatal(err)
	}
	return h
}

// callWorld calls ecs_world, and fails the test when it does not answer.
func (h *agentWorlds) callWorld(t *testing.T) worldResponse {
	t.Helper()
	response, err := h.agent.caller.Call[worldResponse](h.agent.kernel, PluginName, "world", worldRequest{})
	if err != nil {
		t.Fatalf("ecs_world answered %v", err)
	}
	return response
}

// callEntity calls ecs_entity with request.
func (h *agentWorlds) callEntity(request entityRequest) (entityResponse, error) {
	return h.agent.caller.Call[entityResponse](h.agent.kernel, PluginName, "entity", request)
}

// callQuery calls ecs_query with request.
func (h *agentWorlds) callQuery(request queryRequest) (queryResponse, error) {
	return h.agent.caller.Call[queryResponse](h.agent.kernel, PluginName, "query", request)
}

// callSpawn calls ecs_spawn with request.
func (h *agentWorlds) callSpawn(request spawnRequest) (spawnResponse, error) {
	return h.agent.caller.Call[spawnResponse](h.agent.kernel, PluginName, "spawn", request)
}

// callDespawn calls ecs_despawn with request.
func (h *agentWorlds) callDespawn(request despawnRequest) (despawnResponse, error) {
	return h.agent.caller.Call[despawnResponse](h.agent.kernel, PluginName, "despawn", request)
}

// callUpdate calls ecs_update with request.
func (h *agentWorlds) callUpdate(request updateRequest) (updateResponse, error) {
	return h.agent.caller.Call[updateResponse](h.agent.kernel, PluginName, "update", request)
}

// ecs offers an agent the looks ecs_world, ecs_entity and ecs_query,
// read-only, and the writes ecs_spawn, ecs_despawn and ecs_update, which are
// not.
func TestEcsOffersItsLooksReadOnlyAndItsWritesNot(t *testing.T) {
	mcp := &socketPlugin{}
	s := kernel.NewSupervisor(nil)
	terminateAfter(t, s)
	if _, err := s.Spawn(nil, 1, NewPlugin(), mcp); err != nil {
		t.Fatal(err)
	}
	var offered []string
	for _, entry := range mcp.socket.Entries() {
		if entry.Plugin != PluginName {
			continue
		}
		name := entry.Value.Name()
		offered = append(offered, name)
		if look := name == "world" || name == "entity" || name == "query"; entry.Value.ReadOnly() != look {
			t.Errorf("ecs_%s is read-only: %t, want %t", name, entry.Value.ReadOnly(), look)
		}
	}
	if want := []string{"world", "entity", "query", "spawn", "despawn", "update"}; !slices.Equal(offered, want) {
		t.Fatalf("ecs offers %v, want %v", offered, want)
	}
}

// ecs_world answers every world's census: its entities, free indices, index
// space and agent writes, and each component's population, by name.
func TestTheWorldCapabilityAnswersEveryWorldsCensus(t *testing.T) {
	h := spawnAgentWorlds(t)
	a := h.game.Spawn()
	b := h.game.Spawn()
	c := h.game.Spawn()
	h.game.Add(a, position{X: 1})
	h.game.Add(a, velocity{X: 2})
	h.game.Add(b, position{})
	h.game.Add(b, frozen{})
	h.game.Add(c, holder{Target: a})
	h.game.Despawn(b)
	h.sim.Add(h.sim.Spawn(), position{})

	want := worldResponse{Worlds: []worldCensusEntry{
		{World: "game", Entities: 2, FreeIndices: 1, IndexSpace: 3, Components: []componentPopulationEntry{
			{"frozen", 0}, {"holder", 1}, {"position", 1}, {"reading", 0}, {"velocity", 1},
		}},
		{World: "sim", Entities: 1, IndexSpace: 1, Components: []componentPopulationEntry{{"position", 1}}},
	}}
	if got := h.callWorld(t); !reflect.DeepEqual(got, want) {
		t.Fatalf("ecs_world answered %+v, want %+v", got, want)
	}
}

// ecs_entity answers an entity's components, sorted by name, each valued as a
// save writes it, an entity and a ref as their exact decimal handles and an
// unexported field left out, whichever form the entity is given in.
func TestTheEntityCapabilityAnswersValuesAsASaveWritesThem(t *testing.T) {
	h := spawnAgentWorlds(t)
	// A generation past 2^21 makes a handle past 2^53, which a float64 rounds.
	target := makeEntity(1<<21, 1<<30)
	if err := h.game.CreateAt(target); err != nil {
		t.Fatal(err)
	}
	e := h.game.Spawn()
	h.game.Add(e, position{X: 1.5, Y: -2})
	h.game.Add(e, holder{Target: target, Name: h.names.New("bob"), Count: 3, hidden: 9})
	h.game.Add(e, frozen{})

	var save bytes.Buffer
	if err := h.game.Save(&save); err != nil {
		t.Fatal(err)
	}
	decoder := json.NewDecoder(&save)
	decoder.UseNumber()
	var saved struct{ Entities []map[string]any }
	if err := decoder.Decode(&saved); err != nil {
		t.Fatal(err)
	}
	want := entityResponse{World: "game", Entity: formatEntity(e), Components: []componentValueEntry{}}
	for _, entity := range saved.Entities {
		if entity["entity"] != json.Number(strconv.FormatUint(SerializeEntity(e), 10)) {
			continue
		}
		for _, name := range []ComponentName{"frozen", "holder", "position"} {
			want.Components = append(want.Components, componentValueEntry{Name: name, Value: entity[string(name)]})
		}
	}
	held := want.Components[1].Value.(map[string]any)
	if held["Target"] != json.Number(strconv.FormatUint(SerializeEntity(target), 10)) || held["hidden"] != nil {
		t.Fatalf("the save wrote the holder as %v", held)
	}

	for _, given := range []string{formatEntity(e), "Entity(" + formatEntity(e) + ")", strconv.FormatUint(SerializeEntity(e), 10)} {
		got, err := h.callEntity(entityRequest{World: "game", Entity: given})
		if err != nil {
			t.Fatalf("ecs_entity of %s answered %v", given, err)
		}
		if !reflect.DeepEqual(got, want) {
			t.Fatalf("ecs_entity of %s answered %+v, want %+v", given, got, want)
		}
	}

	got, err := h.callEntity(entityRequest{World: "game", Entity: formatEntity(e), Components: []ComponentName{"velocity", "position"}})
	if err != nil {
		t.Fatal(err)
	}
	if want := []componentValueEntry{want.Components[2]}; !reflect.DeepEqual(got.Components, want) {
		t.Fatalf("ecs_entity of position and velocity answered %+v, want only %+v", got.Components, want)
	}
}

// A component whose value JSON cannot hold carries an error in place of its
// value, and its entity's other components are answered as ever.
func TestTheEntityCapabilityAnswersAnUnencodableComponentAsAnError(t *testing.T) {
	h := spawnAgentWorlds(t)
	h.sim.Spawn()
	e := h.sim.Spawn()
	h.sim.Add(e, position{X: 4})
	g := h.game.Spawn()
	h.game.Add(g, reading{Value: float32(math.NaN())})
	h.game.Add(g, position{X: 4})

	got, err := h.callEntity(entityRequest{World: "game", Entity: formatEntity(g)})
	if err != nil {
		t.Fatal(err)
	}
	if len(got.Components) != 2 || got.Components[0].Name != "position" || got.Components[0].Error != "" {
		t.Fatalf("ecs_entity answered %+v, want position valued and reading erring", got.Components)
	}
	if reading := got.Components[1]; reading.Name != "reading" || reading.Value != nil || !strings.Contains(reading.Error, "NaN") {
		t.Fatalf("ecs_entity answered the reading as %+v, want an error naming the NaN", reading)
	}
	got, err = h.callEntity(entityRequest{World: "sim", Entity: formatEntity(e)})
	if err != nil {
		t.Fatal(err)
	}
	if want := (entityResponse{World: "sim", Entity: "1v1", Components: []componentValueEntry{
		{Name: "position", Value: map[string]any{"X": json.Number("4"), "Y": json.Number("0")}},
	}}); !reflect.DeepEqual(got, want) {
		t.Fatalf("ecs_entity in sim answered %+v, want %+v", got, want)
	}
}

// ecs_entity refuses, as Unavailable, a malformed, zero or dead entity, a
// component its world does not have, and a world it cannot tell.
func TestTheEntityCapabilityRefusesWhatItCannotAnswer(t *testing.T) {
	h := spawnAgentWorlds(t)
	dead := h.game.Spawn()
	h.game.Despawn(dead)
	reused := h.game.Spawn()
	h.sim.Spawn()
	for _, test := range []struct {
		request entityRequest
		want    []string
	}{
		{entityRequest{World: "game", Entity: "seven"}, []string{`"seven" is not an entity: give it as 7v2, Entity(7v2) or its decimal handle`}},
		{entityRequest{World: "game", Entity: "7v"}, []string{"is not an entity"}},
		{entityRequest{World: "game", Entity: "7v2v3"}, []string{"is not an entity"}},
		{entityRequest{World: "game", Entity: "Entity(7v2"}, []string{"is not an entity"}},
		{entityRequest{World: "game", Entity: "-1"}, []string{"is not an entity"}},
		{entityRequest{World: "game", Entity: ""}, []string{"is not an entity"}},
		{entityRequest{World: "game", Entity: "0"}, []string{`"0" is NoEntity`}},
		{entityRequest{World: "game", Entity: "Entity(0v0)"}, []string{"is NoEntity"}},
		{entityRequest{World: "game", Entity: formatEntity(dead)}, []string{
			formatEntity(dead) + " is not alive in world game; index 0 now holds " + formatEntity(reused),
		}},
		{entityRequest{World: "game", Entity: "999v1"}, []string{"999v1 is not alive in world game"}},
		{entityRequest{World: "game", Entity: formatEntity(reused), Components: []ComponentName{"position", "speed"}}, []string{
			`no component of world game is named "speed"; its components are frozen, holder, position, reading, velocity`,
		}},
		{entityRequest{World: "nowhere", Entity: formatEntity(reused)}, []string{`no world is named "nowhere"; the worlds are game, sim`}},
		{entityRequest{Entity: formatEntity(reused)}, []string{"the game has 2 worlds: give world as one of game, sim"}},
	} {
		_, err := h.callEntity(test.request)
		var unavailable capability.Unavailable
		if !errors.As(err, &unavailable) {
			t.Errorf("ecs_entity of %+v answered %v, want Unavailable", test.request, err)
			continue
		}
		for _, said := range test.want {
			if !strings.Contains(unavailable.Reason, said) {
				t.Errorf("ecs_entity of %+v refused with %q, which never says %q", test.request, unavailable.Reason, said)
			}
		}
	}
	if _, err := h.callEntity(entityRequest{World: "game", Entity: "999v1"}); err == nil || strings.Contains(err.Error(), "now holds") {
		t.Errorf("ecs_entity of an index never handed out answered %v, want a refusal naming no holder", err)
	}
}

// ecs_query answers the live entities holding every named component, in
// index order, each with only those components, sorted by name and valued as
// ecs_entity values them; a name given twice counts once.
func TestTheQueryCapabilityAnswersEveryMatchInIndexOrder(t *testing.T) {
	h := spawnAgentWorlds(t)
	a := h.game.Spawn()
	b := h.game.Spawn()
	c := h.game.Spawn()
	d := h.game.Spawn()
	h.game.Add(a, position{X: 1})
	h.game.Add(a, velocity{X: 2})
	h.game.Add(a, frozen{})
	h.game.Add(b, position{X: 3})
	h.game.Add(c, velocity{X: 4, Y: 5})
	h.game.Add(c, position{Y: 6})
	h.game.Add(d, position{})
	h.game.Add(d, velocity{})
	h.game.Despawn(d)
	h.sim.Add(h.sim.Spawn(), position{})

	got, err := h.callQuery(queryRequest{World: "game", Components: []ComponentName{"velocity", "position", "velocity"}})
	if err != nil {
		t.Fatal(err)
	}
	value := func(x, y string) map[string]any { return map[string]any{"X": json.Number(x), "Y": json.Number(y)} }
	want := queryResponse{World: "game", Total: 2, Entities: []queryMatchEntry{
		{Entity: formatEntity(a), Components: []componentValueEntry{{Name: "position", Value: value("1", "0")}, {Name: "velocity", Value: value("2", "0")}}},
		{Entity: formatEntity(c), Components: []componentValueEntry{{Name: "position", Value: value("0", "6")}, {Name: "velocity", Value: value("4", "5")}}},
	}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("ecs_query of position and velocity answered %+v, want %+v", got, want)
	}

	got, err = h.callQuery(queryRequest{World: "game", Components: []ComponentName{"holder"}})
	if err != nil {
		t.Fatal(err)
	}
	if want := (queryResponse{World: "game", Entities: []queryMatchEntry{}}); !reflect.DeepEqual(got, want) {
		t.Fatalf("ecs_query of a component no entity holds answered %+v, want %+v", got, want)
	}
}

// ecs_query answers the first limit matches, 50 when it is left out, with how
// many matched and whether fewer came back.
func TestTheQueryCapabilityAnswersTheFirstLimitMatchesWithTheirTotal(t *testing.T) {
	h := spawnAgentWorlds(t)
	matches := make([]Entity, 600)
	for i := range matches {
		matches[i] = h.game.Spawn()
		h.game.Add(matches[i], frozen{})
		h.game.Add(h.game.Spawn(), position{})
	}
	for _, test := range []struct {
		limit, total, shown int
	}{
		{0, 600, 50},
		{3, 600, 3},
		{500, 600, 500},
		{500, 450, 450},
		{450, 450, 450},
	} {
		for _, e := range matches[test.total:] {
			h.game.Remove[frozen](e)
		}
		got, err := h.callQuery(queryRequest{World: "game", Components: []ComponentName{"frozen"}, Limit: test.limit})
		if err != nil {
			t.Fatalf("ecs_query of limit %d answered %v", test.limit, err)
		}
		if got.Total != test.total || got.Truncated != (test.shown < test.total) || len(got.Entities) != test.shown {
			t.Fatalf("ecs_query of limit %d over %d matches answered %d of %d, truncated %t, want %d", test.limit, test.total, len(got.Entities), got.Total, got.Truncated, test.shown)
		}
		for i, entry := range got.Entities {
			if want := []componentValueEntry{{Name: "frozen", Value: map[string]any{}}}; entry.Entity != formatEntity(matches[i]) || !reflect.DeepEqual(entry.Components, want) {
				t.Fatalf("ecs_query of limit %d answered %+v at %d, want %s holding %+v", test.limit, entry, i, formatEntity(matches[i]), want)
			}
		}
	}
}

// ecs_query refuses, as Unavailable, no component name, a name its world does
// not have, a limit below 0 or above 500, and a world it cannot tell.
func TestTheQueryCapabilityRefusesWhatItCannotAnswer(t *testing.T) {
	h := spawnAgentWorlds(t)
	h.game.Add(h.game.Spawn(), position{})
	components := "frozen, holder, position, reading, velocity"
	for _, test := range []struct {
		request queryRequest
		want    string
	}{
		{queryRequest{World: "game"}, "a query names at least one component; the components of world game are " + components},
		{queryRequest{World: "game", Components: []ComponentName{}}, "names at least one component"},
		{queryRequest{World: "game", Components: []ComponentName{"position", "speed"}}, `no component of world game is named "speed"; its components are ` + components},
		{queryRequest{World: "game", Components: []ComponentName{"position"}, Limit: -1}, "limit -1 is out of range: give 1 to 500, or 0 for 50"},
		{queryRequest{World: "game", Components: []ComponentName{"position"}, Limit: 501}, "limit 501 is out of range"},
		{queryRequest{World: "nowhere", Components: []ComponentName{"position"}}, `no world is named "nowhere"`},
		{queryRequest{Components: []ComponentName{"position"}}, "the game has 2 worlds"},
	} {
		_, err := h.callQuery(test.request)
		var unavailable capability.Unavailable
		if !errors.As(err, &unavailable) || !strings.Contains(unavailable.Reason, test.want) {
			t.Errorf("ecs_query of %+v answered %v, want Unavailable saying %q", test.request, err, test.want)
		}
	}
}

// A world is found by its type's short name or its qualified name, or left
// out when it is the only one; a short name two world types share is refused
// naming their qualified names.
func TestTheWorldListFindsAWorldByItsName(t *testing.T) {
	gameA := worldEntry{name: "Game", qualifiedName: "a/sim.Game"}
	gameB := worldEntry{name: "Game", qualifiedName: "b/sim.Game"}
	view := worldEntry{name: "View", qualifiedName: "a/sim.View"}
	worlds := worldList{entries: []worldEntry{gameB, view, gameA}}
	for _, test := range []struct {
		worlds  worldList
		name    string
		want    string
		refusal string
		refused bool
	}{
		{worlds, "View", "a/sim.View", "", false},
		{worlds, "a/sim.Game", "a/sim.Game", "", false},
		{worlds, "Game", "", `2 worlds are named "Game": give world as one of a/sim.Game, b/sim.Game`, true},
		{worlds, "", "", "the game has 3 worlds: give world as one of Game, View", true},
		{worlds, "Ghost", "", `no world is named "Ghost"; the worlds are Game, View`, true},
		{worldList{entries: []worldEntry{view}}, "", "a/sim.View", "", false},
		{worldList{}, "", "", "the game has registered no ecs world", true},
	} {
		found, err := test.worlds.find(test.name)
		var unavailable capability.Unavailable
		switch {
		case test.refused && (!errors.As(err, &unavailable) || unavailable.Reason != test.refusal):
			t.Errorf("finding %q answered %v, want the refusal %q", test.name, err, test.refusal)
		case !test.refused && (err != nil || found.qualifiedName != test.want):
			t.Errorf("finding %q answered %q and %v, want %q", test.name, found.qualifiedName, err, test.want)
		}
	}
}

// ecs_spawn spawns an entity holding the components given, each decoded over
// its zero value, an entity and a ref read as their exact decimal handles,
// and counts in its world's agentWrites; given none, it spawns a bare entity.
func TestTheSpawnCapabilitySpawnsAnEntityHoldingItsComponents(t *testing.T) {
	h := spawnAgentWorlds(t)
	// A generation past 2^21 makes a handle past 2^53, which a float64 rounds.
	target := makeEntity(1<<21, 1<<30)
	if err := h.game.CreateAt(target); err != nil {
		t.Fatal(err)
	}
	name := h.names.New("bob")

	got, err := h.callSpawn(spawnRequest{World: "game", Components: map[ComponentName]any{
		"position": map[string]any{"X": 1.5},
		"holder": map[string]any{
			"Target": json.Number(strconv.FormatUint(SerializeEntity(target), 10)),
			"Name":   SerializeRef(name),
			"Count":  3,
		},
		"frozen": map[string]any{},
	}})
	if err != nil {
		t.Fatalf("ecs_spawn answered %v", err)
	}
	e, err := parseEntity(got.Entity)
	if err != nil || got.World != "game" || !h.game.Alive(e) {
		t.Fatalf("ecs_spawn answered %+v, want a live entity of game", got)
	}
	if mask, _ := h.game.ComponentMask(e); len(slices.Collect(maskIDs(&mask))) != 3 {
		t.Errorf("the spawned entity holds %d components, want 3", len(slices.Collect(maskIDs(&mask))))
	}
	if got := *h.game.Get[position](e); got != (position{X: 1.5}) {
		t.Errorf("the spawned position is %+v, want X 1.5 and Y zero", got)
	}
	if got := *h.game.Get[holder](e); got != (holder{Target: target, Name: name, Count: 3}) {
		t.Errorf("the spawned holder is %+v, want its target, its name and a count of 3", got)
	}
	if !h.game.Has[frozen](e) {
		t.Error("the spawned entity is not frozen")
	}

	bare, err := h.callSpawn(spawnRequest{World: "sim"})
	if err != nil {
		t.Fatalf("ecs_spawn of a bare entity answered %v", err)
	}
	if e, _ := parseEntity(bare.Entity); !h.sim.Alive(e) || h.sim.Has[position](e) {
		t.Fatalf("ecs_spawn of a bare entity answered %+v, want a live entity of sim holding nothing", bare)
	}
	if census := h.callWorld(t); census.Worlds[0].AgentWrites != 1 || census.Worlds[1].AgentWrites != 1 {
		t.Fatalf("ecs_world counts %d and %d agent writes, want one in each world", census.Worlds[0].AgentWrites, census.Worlds[1].AgentWrites)
	}
}

// ecs_despawn despawns an entity and answers that it was alive; an entity
// already gone is answered as not alive, changing nothing, and counts in no
// agentWrites.
func TestTheDespawnCapabilityAnswersWhetherTheEntityWasAlive(t *testing.T) {
	h := spawnAgentWorlds(t)
	e := h.game.Spawn()
	h.game.Add(e, position{X: 1})
	for _, wasAlive := range []bool{true, false} {
		got, err := h.callDespawn(despawnRequest{Entity: formatEntity(e), World: "game"})
		if err != nil {
			t.Fatalf("ecs_despawn answered %v", err)
		}
		if want := (despawnResponse{World: "game", Entity: formatEntity(e), WasAlive: wasAlive}); got != want {
			t.Fatalf("ecs_despawn answered %+v, want %+v", got, want)
		}
	}
	if h.game.Alive(e) {
		t.Fatal("the despawned entity is alive")
	}
	if writes := h.callWorld(t).Worlds[0].AgentWrites; writes != 1 {
		t.Fatalf("ecs_world counts %d agent writes, want the one despawn that changed the world", writes)
	}
	var unavailable capability.Unavailable
	if _, err := h.callDespawn(despawnRequest{Entity: "seven", World: "game"}); !errors.As(err, &unavailable) {
		t.Fatalf("ecs_despawn of a malformed entity answered %v, want Unavailable", err)
	}
}

// ecs_update merges set over the values the entity holds and adds what it
// lacks over zero, removes remove, and answers each component's outcome,
// sorted by name; an unexported field keeps its value, and a value sent back
// as ecs_entity answered it is unchanged and writes nothing.
func TestTheUpdateCapabilityAnswersEachComponentsOutcome(t *testing.T) {
	h := spawnAgentWorlds(t)
	e := h.game.Spawn()
	h.game.Add(e, position{X: 1, Y: 2})
	h.game.Add(e, holder{Count: 3, hidden: 9})
	h.game.Add(e, frozen{})
	read, err := h.callEntity(entityRequest{World: "game", Entity: formatEntity(e), Components: []ComponentName{"holder"}})
	if err != nil {
		t.Fatal(err)
	}

	got, err := h.callUpdate(updateRequest{World: "game", Entity: formatEntity(e),
		Set: map[ComponentName]any{
			"position": map[string]any{"X": 5},
			"velocity": map[string]any{"Y": -1},
			"holder":   read.Components[0].Value,
		},
		Remove: []ComponentName{"reading", "frozen"},
	})
	if err != nil {
		t.Fatalf("ecs_update answered %v", err)
	}
	want := updateResponse{World: "game", Entity: formatEntity(e), Components: []componentOutcomeEntry{
		{"frozen", componentOutcomeRemoved},
		{"holder", componentOutcomeUnchanged},
		{"position", componentOutcomeChanged},
		{"reading", componentOutcomeAbsent},
		{"velocity", componentOutcomeAdded},
	}}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("ecs_update answered %+v, want %+v", got, want)
	}
	if got := *h.game.Get[position](e); got != (position{X: 5, Y: 2}) {
		t.Errorf("the position is %+v, want X set to 5 and Y kept", got)
	}
	if got := *h.game.Get[velocity](e); got != (velocity{Y: -1}) {
		t.Errorf("the velocity is %+v, want Y -1 and X zero", got)
	}
	if got := *h.game.Get[holder](e); got != (holder{Count: 3, hidden: 9}) {
		t.Errorf("the holder is %+v, want it as it was, its hidden field kept", got)
	}
	if h.game.Has[frozen](e) {
		t.Error("the entity is still frozen")
	}
	if writes := h.callWorld(t).Worlds[0].AgentWrites; writes != 1 {
		t.Fatalf("ecs_world counts %d agent writes, want 1", writes)
	}

	read, err = h.callEntity(entityRequest{World: "game", Entity: formatEntity(e)})
	if err != nil {
		t.Fatal(err)
	}
	set := map[ComponentName]any{}
	for _, component := range read.Components {
		set[component.Name] = component.Value
	}
	got, err = h.callUpdate(updateRequest{World: "game", Entity: formatEntity(e), Set: set})
	if err != nil {
		t.Fatalf("ecs_update of the values read answered %v", err)
	}
	for _, entry := range got.Components {
		if entry.Outcome != componentOutcomeUnchanged {
			t.Errorf("ecs_update of %s as read answered %s, want unchanged", entry.Name, entry.Outcome)
		}
	}
	if writes := h.callWorld(t).Worlds[0].AgentWrites; writes != 1 {
		t.Fatalf("ecs_world counts %d agent writes after an update that changed nothing, want still 1", writes)
	}
}

// Observers see an agent's spawn, change and removal as a system's, and see
// nothing of a value sent back unedited.
func TestObserversSeeAnAgentsWritesAndNothingOfAnUneditedOne(t *testing.T) {
	h := spawnAgentWorlds(t)
	ObservationResetSystem(nil, kernel.NoArg{}, h.game)
	spawned, err := h.callSpawn(spawnRequest{World: "game", Components: map[ComponentName]any{"position": map[string]any{"X": 1}}})
	if err != nil {
		t.Fatal(err)
	}
	e, _ := parseEntity(spawned.Entity)
	for _, step := range []struct {
		set    map[ComponentName]any
		remove []ComponentName
		want   map[Entity]observedDelta[position]
	}{
		{want: map[Entity]observedDelta[position]{e: {Delta: DeltaAdded, Value: position{X: 1}}}},
		{set: map[ComponentName]any{"position": map[string]any{"X": 1, "Y": 0}}, want: map[Entity]observedDelta[position]{}},
		{set: map[ComponentName]any{"position": map[string]any{"Y": 2}}, want: map[Entity]observedDelta[position]{
			e: {Delta: DeltaChanged, Value: position{X: 1, Y: 2}, Previous: position{X: 1}},
		}},
		{remove: []ComponentName{"position"}, want: map[Entity]observedDelta[position]{
			e: {Delta: DeltaRemoved, Value: position{X: 1, Y: 2}, Previous: position{X: 1, Y: 2}},
		}},
	} {
		if step.set != nil || step.remove != nil {
			if _, err := h.callUpdate(updateRequest{World: "game", Entity: spawned.Entity, Set: step.set, Remove: step.remove}); err != nil {
				t.Fatal(err)
			}
		}
		if got := collectDeltas(h.positions); !reflect.DeepEqual(got, step.want) {
			t.Fatalf("after setting %v and removing %v, observers saw %+v, want %+v", step.set, step.remove, got, step.want)
		}
		ObservationResetSystem(nil, kernel.NoArg{}, h.game)
	}
}

// A write with one bad part is refused whole, as Unavailable, naming every
// part that failed, and changes nothing.
func TestAWriteWithOneBadPartChangesNothing(t *testing.T) {
	h := spawnAgentWorlds(t)
	e := h.game.Spawn()
	h.game.Add(e, position{X: 1, Y: 2})
	h.game.Add(e, holder{Count: 3, hidden: 9})
	h.game.Add(e, frozen{})
	dead := h.game.Spawn()
	h.game.Despawn(dead)
	entity := formatEntity(e)
	before, err := h.callEntity(entityRequest{World: "game", Entity: entity})
	if err != nil {
		t.Fatal(err)
	}
	census := h.callWorld(t)
	for _, test := range []struct {
		capability string
		request    any
		want       []string
	}{
		{"spawn", spawnRequest{World: "game", Components: map[ComponentName]any{"position": map[string]any{"X": 1}, "speed": map[string]any{}}}, []string{
			`nothing was applied: no component of world game is named "speed"`,
		}},
		{"spawn", spawnRequest{World: "game", Components: map[ComponentName]any{"position": map[string]any{"X": "fast"}, "velocity": map[string]any{"Z": 1}}}, []string{
			"nothing was applied: the value for position does not fit it", "give it in the shape ecs_entity shows it",
			`the value for velocity does not fit it: it has no field Z; its fields are as ecs_entity shows them: {"X":0,"Y":0}`,
		}},
		{"spawn", spawnRequest{World: "game", Components: map[ComponentName]any{"holder": map[string]any{"hidden": 1}, "position": 5}}, []string{
			"the value for holder does not fit it: it has no field hidden", "the value for position does not fit it",
		}},
		{"update", updateRequest{World: "game", Entity: entity, Set: map[ComponentName]any{"position": map[string]any{"X": 9}}, Remove: []ComponentName{"frozen", "ghost"}}, []string{
			`nothing was applied: no component of world game is named "ghost"`,
		}},
		{"update", updateRequest{World: "game", Entity: entity, Set: map[ComponentName]any{"position": map[string]any{"X": 9}}, Remove: []ComponentName{"frozen", "frozen", "position"}}, []string{
			"frozen is named twice in remove: name it once", "position is named in both set and remove: name it once",
		}},
		{"update", updateRequest{World: "game", Entity: entity, Set: map[ComponentName]any{"frozen": map[string]any{"Cold": true}, "velocity": map[string]any{"X": 1e40}}}, []string{
			"the value for frozen does not fit it: it has no field Cold", "the value for velocity does not fit it",
		}},
		{"update", updateRequest{World: "game", Entity: entity}, []string{
			"an update names at least one component to set or remove; the components of world game are frozen, holder, position, reading, velocity",
		}},
		{"update", updateRequest{World: "game", Entity: formatEntity(dead), Set: map[ComponentName]any{"position": map[string]any{}}}, []string{
			formatEntity(dead) + " is not alive in world game",
		}},
	} {
		var err error
		switch request := test.request.(type) {
		case spawnRequest:
			_, err = h.callSpawn(request)
		case updateRequest:
			_, err = h.callUpdate(request)
		}
		var unavailable capability.Unavailable
		if !errors.As(err, &unavailable) {
			t.Errorf("ecs_%s of %+v answered %v, want Unavailable", test.capability, test.request, err)
			continue
		}
		for _, said := range test.want {
			if !strings.Contains(unavailable.Reason, said) {
				t.Errorf("ecs_%s of %+v refused with %q, which never says %q", test.capability, test.request, unavailable.Reason, said)
			}
		}
	}
	if after, err := h.callEntity(entityRequest{World: "game", Entity: entity}); err != nil || !reflect.DeepEqual(after, before) {
		t.Errorf("after the refusals the entity is %+v (%v), want %+v", after, err, before)
	}
	if after := h.callWorld(t); !reflect.DeepEqual(after, census) {
		t.Errorf("after the refusals ecs_world answered %+v, want %+v", after, census)
	}
}

// A spawn in a world whose allocation range is used up is refused as
// Unavailable, and spawns nothing.
func TestASpawnInAWorldWhoseRangeIsUsedUpIsRefused(t *testing.T) {
	h := spawnAgentWorlds(t)
	for range 4 {
		h.sim.Spawn()
	}
	census := h.callWorld(t)
	_, err := h.callSpawn(spawnRequest{World: "sim", Components: map[ComponentName]any{"position": map[string]any{}}})
	var unavailable capability.Unavailable
	if !errors.As(err, &unavailable) || unavailable.Reason != "world sim has used up its allocation range: nothing was spawned" {
		t.Fatalf("ecs_spawn in a full world answered %v, want it refused as its range used up", err)
	}
	if after := h.callWorld(t); !reflect.DeepEqual(after, census) {
		t.Fatalf("after the refused spawn ecs_world answered %+v, want %+v", after, census)
	}
}

// ecs's allocation gate: a beat of a system over a world allocates nothing
// once warm, with mcp listed, a callerPlugin declaring its socket so ecs binds
// its capabilities, and nothing called, as without it.
func TestABeatOfSystemsAllocatesNothingWithMcpListedAndNothingCalled(t *testing.T) {
	for _, mcpListed := range []bool{false, true} {
		t.Run(fmt.Sprintf("mcp=%t", mcpListed), func(t *testing.T) {
			var w World[game]
			plugins := []kernel.Plugin{NewPlugin(), testPlugin{init: func(c *kernel.Configurator) {
				RegisterWorld[game](c, WorldOptions{Entities: 1000})
				RegisterComponent[game, position](c, "position")
				RegisterComponent[game, velocity](c, "velocity")
				RegisterWorld[sim](c, WorldOptions{})
				c.InitResource(settings{Speed: 1})
				moveTask := c.RegisterTask2(move)
				c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event runEvent) (runEvent, kernel.JobHandle) {
					return event, ex.Schedule(moveTask, tick{Dt: 1}, in).Handle()
				})
				w = declare[World[game]](c)
			}}}
			if mcpListed {
				plugins = append(plugins, &callerPlugin{})
			}
			s := kernel.NewSupervisor(nil)
			terminateAfter(t, s)
			id, err := s.Spawn(nil, 4, plugins...)
			if err != nil {
				t.Fatal(err)
			}
			for i := range 1000 {
				e := w.Spawn()
				w.Add(e, position{})
				w.Add(e, velocity{X: float32(i)})
			}
			k := s.GetKernel(id)
			signal := kernel.NewSignal()
			beat := func() {
				_, done := k.Publish(runEvent{})
				k.Notify(signal, done)
				<-signal.C()
			}
			for range 8 {
				beat()
			}
			if allocations := testing.AllocsPerRun(100, beat); allocations != 0 {
				t.Errorf("a beat allocated %v times, want none", allocations)
			}
		})
	}
}
