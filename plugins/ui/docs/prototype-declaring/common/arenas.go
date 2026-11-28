package common

import "reflect"

// Arenas keeps one growing store per type it was ever given, so a value of a
// type ui has never heard of is kept without being boxed: the store hands back a
// pointer, and a pointer goes into an interface without allocating. The stores
// keep their memory from frame to frame. The zero Arenas is ready.
type Arenas struct {
	stores map[reflect.Type]resetter
}

func (a *Arenas) Put[T any](value T) *T {
	key := reflect.TypeFor[T]()
	found, ok := a.stores[key].(*store[T])
	if !ok {
		if a.stores == nil {
			a.stores = map[reflect.Type]resetter{}
		}
		found = &store[T]{}
		a.stores[key] = found
	}
	return found.put(value)
}

func (a *Arenas) Reset() {
	for _, each := range a.stores {
		each.reset()
	}
}

type resetter interface{ reset() }

// store grows by blocks, so a pointer it handed out stays good as it grows.
type store[T any] struct {
	blocks []*[64]T
	used   int
}

func (s *store[T]) put(value T) *T {
	block, index := s.used/64, s.used%64
	if block == len(s.blocks) {
		s.blocks = append(s.blocks, new([64]T))
	}
	s.blocks[block][index] = value
	s.used++
	return &s.blocks[block][index]
}

func (s *store[T]) reset() { s.used = 0 }
