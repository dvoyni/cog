package ecs

import (
	"cmp"
	"fmt"
	"strconv"
	"strings"
)

// Entity is an identity in one world: an index and a generation, 64 bits in
// all. It holds no data itself. Generations start at 1, so no live entity is
// NoEntity.
type Entity uint64

// NoEntity is no entity.
const NoEntity Entity = 0

func makeEntity(index, generation uint32) Entity {
	return Entity(uint64(generation)<<32 | uint64(index))
}

// parseEntity reads an entity as an agent gives it: "7v2", its index and
// generation, as formatEntity writes it, "Entity(7v2)", or its decimal handle,
// as SerializeEntity answers it. A malformed one is an error naming the forms,
// and so is NoEntity, which names no entity.
func parseEntity(text string) (Entity, error) {
	inner := strings.TrimSpace(text)
	if strings.HasPrefix(inner, "Entity(") && strings.HasSuffix(inner, ")") {
		inner = inner[len("Entity(") : len(inner)-1]
	}
	var e Entity
	var err error
	if index, generation, ok := strings.Cut(inner, "v"); ok {
		parsedIndex, indexErr := strconv.ParseUint(index, 10, 32)
		parsedGeneration, generationErr := strconv.ParseUint(generation, 10, 32)
		e = makeEntity(uint32(parsedIndex), uint32(parsedGeneration))
		err = cmp.Or(indexErr, generationErr)
	} else {
		var handle uint64
		handle, err = strconv.ParseUint(inner, 10, 64)
		e = Entity(handle)
	}
	if err != nil {
		return NoEntity, fmt.Errorf("%q is not an entity: give it as 7v2, Entity(7v2) or its decimal handle", text)
	}
	if e == NoEntity {
		return NoEntity, fmt.Errorf("%q is NoEntity, which names no entity", text)
	}
	return e, nil
}

// formatEntity writes e as its index and generation, "7v2", the form an
// agent's capabilities answer it in.
func formatEntity(e Entity) string {
	return strconv.FormatUint(uint64(e.index()), 10) + "v" + strconv.FormatUint(uint64(e.generation()), 10)
}

func (e Entity) index() uint32 { return uint32(e) }

func (e Entity) generation() uint32 { return uint32(e >> 32) }

// nextGeneration answers the generation after generation, skipping 0 when it
// wraps.
func nextGeneration(generation uint32) uint32 {
	if generation++; generation == 0 {
		generation++
	}
	return generation
}
