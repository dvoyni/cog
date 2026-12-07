package kernel

import (
	"fmt"
	"reflect"
	"strings"
)

// ExclusiveSocket is the handle to a socket taking one binding, returned by
// DeclareExclusiveSocket.
type ExclusiveSocket[T any] interface {
	// Get answers the socket's binding, or the zero T for an optional socket
	// left unbound. It takes no lock: the binding is a plain value, its
	// thread rules T's own. It panics in Init, before the bindings resolve.
	Get() T
}

// Socket is the handle to a socket taking any number of bindings, returned
// by DeclareSocket.
type Socket[T any] interface {
	// GetAll answers the socket's bindings in plugin order, which the caller
	// must not change. It takes no lock, and panics in Init, before the
	// bindings resolve.
	GetAll() []T
	// Entries answers the bindings GetAll answers, in the same order, each
	// with the plugin that bound it, for a declarer that must know who bound
	// what. The caller must not change them. It takes no lock, and panics in
	// Init, as GetAll does.
	Entries() []SocketEntry[T]
}

// SocketEntry is one binding of a socket, as Socket.Entries answers it.
type SocketEntry[T any] struct {
	// Value is the bound value.
	Value T
	// Plugin is the plugin that bound Value.
	Plugin PluginName
}

// socket is a declared socket of T, both an ExclusiveSocket and a Socket.
type socket[T any] struct {
	// plugin declared the socket.
	plugin              PluginName
	exclusive, optional bool
	// values are the bindings in plugin order, nil until they resolve, and
	// entries the same bindings, each with the plugin that bound it.
	values  []T
	entries []SocketEntry[T]
}

// Get answers the one binding, or the zero T when there is none.
func (s *socket[T]) Get() T {
	values := s.GetAll()
	if len(values) == 0 {
		var zero T
		return zero
	}
	return values[0]
}

// GetAll answers the bindings in plugin order.
func (s *socket[T]) GetAll() []T {
	if s.values == nil {
		panic(fmt.Sprintf("kernel: socket %v read in Init, before the bindings resolve; read it from Start on", reflect.TypeFor[T]()))
	}
	return s.values
}

// Entries answers the bindings in plugin order, each with its plugin.
func (s *socket[T]) Entries() []SocketEntry[T] {
	if s.values == nil {
		panic(fmt.Sprintf("kernel: socket %v read in Init, before the bindings resolve; read it from Start on", reflect.TypeFor[T]()))
	}
	return s.entries
}

// declaredBy answers the plugin that declared s.
func (s *socket[T]) declaredBy() PluginName { return s.plugin }

// resolve takes the bindings of T, then puts the overrides of T in front of
// them in plugin order, each handed what the one before answered, panicking
// on two bindings of an exclusive socket, an override of one taking any
// number, an override answering nil, or no binding left when s is not
// optional. It records in described the plugins binding and overriding it.
func (s *socket[T]) resolve(bindings []socketBinding, overrides []socketOverride, described *SocketDescription) {
	t := reflect.TypeFor[T]()
	entries := []SocketEntry[T]{}
	for _, binding := range bindings {
		if binding.socket != t {
			continue
		}
		described.Binders = append(described.Binders, binding.plugin)
		entries = append(entries, SocketEntry[T]{Value: binding.value.(T), Plugin: binding.plugin})
	}
	if s.exclusive && len(entries) > 1 {
		plugins := make([]string, len(entries))
		for index, entry := range entries {
			plugins[index] = fmt.Sprintf("%q", entry.Plugin)
		}
		panic(fmt.Sprintf("kernel: exclusive socket %v, declared by plugin %q, has %d bindings, from plugins %s",
			t, s.plugin, len(entries), strings.Join(plugins, ", ")))
	}
	for _, override := range overrides {
		if override.socket != t {
			continue
		}
		if !s.exclusive {
			panic(fmt.Sprintf("kernel: plugin %q overrides socket %v, declared by plugin %q, which takes any number of bindings; only an exclusive socket is overridden", override.plugin, t, s.plugin))
		}
		described.Overriders = append(described.Overriders, override.plugin)
		var replaced T
		if len(entries) > 0 {
			replaced = entries[0].Value
		}
		value := override.override.(func(T, bool, bool) T)(replaced, len(entries) > 0, true)
		if any(value) == nil {
			panic(fmt.Sprintf("kernel: plugin %q overrides socket %v, declared by plugin %q, with nil", override.plugin, t, s.plugin))
		}
		entries = []SocketEntry[T]{{Value: value, Plugin: override.plugin}}
	}
	if !s.optional && len(entries) == 0 {
		panic(fmt.Sprintf("kernel: socket %v, declared by plugin %q, has no binding", t, s.plugin))
	}
	values := make([]T, len(entries))
	for index, entry := range entries {
		values[index] = entry.Value
	}
	s.values = values
	s.entries = entries
}

// resolvableSocket is a socket of any T, as the kernel holds it until its
// bindings resolve.
type resolvableSocket interface {
	// declaredBy answers the plugin that declared the socket.
	declaredBy() PluginName
	// resolve takes the socket's own from bindings, every binding in plugin
	// order, then puts its own of overrides in front of them, every override
	// in plugin order, panicking if they break its exclusive or optional, it
	// refuses an override, or an override answers nil. It records in
	// described the plugins binding and overriding it.
	resolve(bindings []socketBinding, overrides []socketOverride, described *SocketDescription)
}

// socketBinding is one value a plugin binds to the socket of a type.
type socketBinding struct {
	socket reflect.Type
	plugin PluginName
	value  any
	// ifDeclared is set for a binding of BindSocketIfDeclared, dropped
	// instead of panicking when no plugin declares its socket.
	ifDeclared bool
}

// socketOverride is one override a plugin puts on the socket of a type, as
// OverrideSocket takes it.
type socketOverride struct {
	socket reflect.Type
	plugin PluginName
	// override is the func(T, bool, bool) T of the socket's T.
	override any
	// undeclared calls override as it is called when no plugin declares its
	// socket, its answer dropped.
	undeclared func()
}
