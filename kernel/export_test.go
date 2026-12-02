package kernel

import "reflect"

// ResourceTypes answers the type of every resource initialized so far in the
// kernel being configured, in the order initialized, for the external tests
// that read what a composition of plugins installs.
func (c *Configurator) ResourceTypes() []reflect.Type {
	types := make([]reflect.Type, len(c.kernel.resources))
	for t, r := range c.kernel.resources {
		types[r.index] = t
	}
	return types
}
