package ecs

import (
	"bytes"
	"encoding/json"
	"fmt"
	"maps"
	"reflect"
	"slices"
	"strings"
	"unsafe"
)

// componentOutcome is what an agent's write did to one component it named.
type componentOutcome string

const (
	// componentOutcomeAdded is a component the entity did not hold, added.
	componentOutcomeAdded componentOutcome = "added"
	// componentOutcomeChanged is a component the entity held, given a value
	// that encodes otherwise than the one it had.
	componentOutcomeChanged componentOutcome = "changed"
	// componentOutcomeUnchanged is a component the entity held, given a value
	// that encodes as the one it had, so nothing was written.
	componentOutcomeUnchanged componentOutcome = "unchanged"
	// componentOutcomeRemoved is a component the entity held, removed.
	componentOutcomeRemoved componentOutcome = "removed"
	// componentOutcomeAbsent is a component named to remove that the entity
	// did not hold.
	componentOutcomeAbsent componentOutcome = "absent"
)

// componentWrite is one value an agent's write gives an entity, decoded and
// checked under the world's barrier but not applied yet, so a request with
// one bad entry applies none.
type componentWrite struct {
	component ComponentInfo
	// value is the component's bytes, decoded over its zero value or over
	// the value the entity holds.
	value []byte
	// outcome is added, changed or unchanged.
	outcome componentOutcome
}

// stageComponentWrites stages each of values, by component name, for e in
// world, or for a new entity when e is NoEntity, sorted by name, as
// stageComponentWrite does, and answers why each entry that failed did:
// a name no component of the world has, or a value refused.
func stageComponentWrites[W WorldID](world World[W], e Entity, values map[ComponentName]any) ([]componentWrite, []string) {
	writes := make([]componentWrite, 0, len(values))
	var refusals []string
	for _, name := range slices.Sorted(maps.Keys(values)) {
		s, err := world.world.findStore(name)
		if err != nil {
			refusals = append(refusals, err.Error())
			continue
		}
		var current []byte
		if e != NoEntity {
			current = world.ReadRaw(e, s.component.ID)
		}
		write, err := stageComponentWrite(s.component, current, values[name])
		if err != nil {
			refusals = append(refusals, fmt.Sprintf("the value for %s does not fit it: %v", name, err))
			continue
		}
		writes = append(writes, write)
	}
	return writes, refusals
}

// stageComponentWrite decodes given, a value in the form ecs_entity answers
// one, over current, the bytes of the value an entity holds of the component
// info describes, or over its zero value when current is nil: a field given
// leaves out keeps the value it had. It answers the write, unchanged when the
// value decoded leaves current's bytes as they were, which is how a value
// read and sent back unedited writes nothing. A value that does not decode, or
// names a field the component does not have, is an error saying why.
func stageComponentWrite(info ComponentInfo, current []byte, given any) (componentWrite, error) {
	value := reflect.New(info.Type).UnsafePointer()
	write := componentWrite{component: info, value: unsafe.Slice((*byte)(value), info.Size)}
	copy(write.value, current)
	data, err := json.Marshal(given)
	if err != nil {
		return componentWrite{}, err
	}
	strays, err := unmarshalComponent(info, data, value)
	if err != nil {
		return componentWrite{}, fmt.Errorf("%w; give it in the shape ecs_entity shows it", err)
	}
	if len(strays) > 0 {
		shown, _ := marshalComponent(info, value)
		return componentWrite{}, fmt.Errorf("it has no field %s; its fields are as ecs_entity shows them: %s", strings.Join(strays, ", "), bytes.TrimSpace(shown))
	}
	switch {
	case current == nil:
		write.outcome = componentOutcomeAdded
	case bytes.Equal(write.value, current):
		write.outcome = componentOutcomeUnchanged
	default:
		write.outcome = componentOutcomeChanged
	}
	return write, nil
}
