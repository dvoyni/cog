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
	// Entries answers the bindings GetAll answers, in the same order and
	// wrapped the same way, each with the plugin that bound it, for a
	// declarer that must know who bound what. The caller must not change
	// them. It takes no lock, and panics in Init, as GetAll does.
	Entries() []SocketEntry[T]
}

// SocketEntry is one binding of a socket, as Socket.Entries answers it.
type SocketEntry[T any] struct {
	// Value is the bound value, as the socket's wraps answer it.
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

// resolve takes the bindings of T, or the override of T in their place, each
// wrapped by the wraps of T in plugin order, panicking on an override s
// refuses, two bindings of an exclusive socket, none of one that is not
// optional, or a wrap answering nil. It records in described the plugins
// binding, overriding and wrapping it.
func (s *socket[T]) resolve(bindings, wraps []socketBinding, described *SocketDescription) {
	t := reflect.TypeFor[T]()
	entries := []SocketEntry[T]{}
	for _, binding := range bindings {
		if binding.socket != t {
			continue
		}
		overrides := binding.kind == bindingKindOverride
		switch {
		case described.Overrider != "" && overrides:
			panic(fmt.Sprintf("kernel: socket %v, declared by plugin %q, is overridden twice, by plugins %q and %q", t, s.plugin, described.Overrider, binding.plugin))
		case described.Overrider != "":
			panic(fmt.Sprintf("kernel: plugin %q binds socket %v, declared by plugin %q, after plugin %q overrides it", binding.plugin, t, s.plugin, described.Overrider))
		case overrides && !s.exclusive:
			panic(fmt.Sprintf("kernel: plugin %q overrides socket %v, declared by plugin %q, which takes any number of bindings; only an exclusive socket is overridden", binding.plugin, t, s.plugin))
		case overrides:
			described.Overrider = binding.plugin
			entries = []SocketEntry[T]{{Value: binding.value.(T), Plugin: binding.plugin}}
		default:
			described.Binders = append(described.Binders, binding.plugin)
			entries = append(entries, SocketEntry[T]{Value: binding.value.(T), Plugin: binding.plugin})
		}
	}
	if s.exclusive && len(entries) > 1 {
		plugins := make([]string, len(entries))
		for index, entry := range entries {
			plugins[index] = fmt.Sprintf("%q", entry.Plugin)
		}
		panic(fmt.Sprintf("kernel: exclusive socket %v, declared by plugin %q, has %d bindings, from plugins %s",
			t, s.plugin, len(entries), strings.Join(plugins, ", ")))
	}
	if !s.optional && len(entries) == 0 {
		panic(fmt.Sprintf("kernel: socket %v, declared by plugin %q, has no binding", t, s.plugin))
	}
	for _, wrap := range wraps {
		if wrap.socket != t {
			continue
		}
		described.Wrappers = append(described.Wrappers, wrap.plugin)
		wrapValue := wrap.value.(func(T) T)
		for index := range entries {
			entry := &entries[index]
			entry.Value = wrapValue(entry.Value)
			if any(entry.Value) == nil {
				panic(fmt.Sprintf("kernel: plugin %q wraps socket %v, bound by plugin %q, in nil", wrap.plugin, t, entry.Plugin))
			}
		}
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
	// resolve takes the socket's own from bindings, every binding and
	// override in plugin order, an override in place of the bindings, each
	// wrapped by its own of wraps, every wrap in plugin order, panicking if
	// they break its exclusive or optional, an override is refused, or a
	// wrap answers nil. It records in described the plugins binding,
	// overriding and wrapping it.
	resolve(bindings, wraps []socketBinding, described *SocketDescription)
}

// socketBinding is one value a plugin binds to the socket of a type, or one
// wrap it puts in front of each binding of it, whose value is a func(T) T of
// the socket's T.
type socketBinding struct {
	socket reflect.Type
	plugin PluginName
	value  any
	kind   bindingKind
}

// bindingKind is how a socketBinding binds its value.
type bindingKind uint8

const (
	// bindingKindBind binds as BindSocket does.
	bindingKindBind bindingKind = iota
	// bindingKindBindIfDeclared binds as BindSocketIfDeclared does, dropped
	// instead of panicking when no plugin declares its socket.
	bindingKindBindIfDeclared
	// bindingKindOverride binds as OverrideSocket does, in place of the
	// bindings before it.
	bindingKindOverride
	// bindingKindWrap is a wrap, as WrapSocket puts it.
	bindingKindWrap
)

// verb answers what a plugin does to a socket by k, for composition errors.
func (k bindingKind) verb() string {
	switch k {
	case bindingKindOverride:
		return "overrides"
	case bindingKindWrap:
		return "wraps"
	default:
		return "binds"
	}
}
