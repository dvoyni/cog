package kernel

import (
	"fmt"
	"reflect"
	"strings"
)

// ExclusiveSocket is the handle to a socket taking one implementation,
// returned by DeclareExclusiveSocket.
type ExclusiveSocket[T any] interface {
	// Get answers what the socket's last binding answered, or the zero T for
	// an optional socket left unbound. It takes no lock: the answer is a
	// plain value, its thread rules T's own. It panics in Init, before the
	// bindings resolve.
	Get() T
}

// Socket is the handle to a socket taking any number of values, returned by
// DeclareSocket.
type Socket[T any] interface {
	// GetAll answers the values attached to the socket in plugin order, which
	// the caller must not change. It takes no lock, and panics in Init,
	// before the attachments resolve.
	GetAll() []T
	// Entries answers the values GetAll answers, in the same order, each
	// with the plugin that attached it, for a declarer that must know who
	// attached what. The caller must not change them. It takes no lock, and
	// panics in Init, as GetAll does.
	Entries() []SocketEntry[T]
}

// SocketEntry is one value attached to a socket, as Socket.Entries answers
// it.
type SocketEntry[T any] struct {
	// Value is the value attached.
	Value T
	// Plugin is the plugin that attached Value.
	Plugin PluginName
}

// Fill answers a binding that fills an exclusive socket with value and
// panics when the socket was bound before, so a sole implementation refuses
// another: host binds
// BindSocket(kernel.Fill[platform.WindowsSocket](win32Windows{plugin: p})).
func Fill[T any](value T) func(replaced T, bound, declared bool) T {
	return func(_ T, bound, _ bool) T {
		if bound {
			panic("the socket is already bound")
		}
		return value
	}
}

// socket is a declared socket of T, both an ExclusiveSocket and a Socket.
type socket[T any] struct {
	// plugin declared the socket.
	plugin              PluginName
	exclusive, optional bool
	// values are what the socket answers, nil until they resolve: an
	// exclusive socket's last binding's answer, or a socket's attachments in
	// plugin order; entries are the same, each with the plugin that gave it.
	values  []T
	entries []SocketEntry[T]
}

// Get answers the one value, or the zero T when there is none.
func (s *socket[T]) Get() T {
	values := s.GetAll()
	if len(values) == 0 {
		var zero T
		return zero
	}
	return values[0]
}

// GetAll answers the values in plugin order.
func (s *socket[T]) GetAll() []T {
	if s.values == nil {
		panic(fmt.Sprintf("kernel: socket %v read in Init, before the bindings resolve; read it from Start on", reflect.TypeFor[T]()))
	}
	return s.values
}

// Entries answers the values in plugin order, each with its plugin.
func (s *socket[T]) Entries() []SocketEntry[T] {
	if s.values == nil {
		panic(fmt.Sprintf("kernel: socket %v read in Init, before the bindings resolve; read it from Start on", reflect.TypeFor[T]()))
	}
	return s.entries
}

// declaredBy answers the plugin that declared s.
func (s *socket[T]) declaredBy() PluginName { return s.plugin }

// resolve hands s what plugins gave it, panicking on what s refuses. An
// exclusive s takes its bindings, each called in plugin order with what the
// one before answered, the first with the zero T and bound unset; a binding
// that panics, or one answering nil, panics naming it, and an attachment to
// s panics. A socket of any number takes its attachments in plugin order,
// and a binding of it panics. It panics too when s is not optional and is
// left empty. It records in described the plugins that gave s its values.
func (s *socket[T]) resolve(bindings []socketBinding, attachments []socketAttachment, described *SocketDescription) {
	t := reflect.TypeFor[T]()
	entries := []SocketEntry[T]{}
	for _, attachment := range attachments {
		if attachment.socket != t {
			continue
		}
		if s.exclusive {
			panic(fmt.Sprintf("kernel: plugin %q attaches to socket %v, declared by plugin %q, which is exclusive; an exclusive socket is bound with BindSocket", attachment.plugin, t, s.plugin))
		}
		described.Binders = append(described.Binders, attachment.plugin)
		entries = append(entries, SocketEntry[T]{Value: attachment.value.(T), Plugin: attachment.plugin})
	}
	var answer any
	var binders []PluginName
	for _, binding := range bindings {
		if binding.socket != t {
			continue
		}
		if !s.exclusive {
			panic(fmt.Sprintf("kernel: plugin %q binds socket %v, declared by plugin %q, which takes any number of values; only an exclusive socket is bound, and this one is attached to with AttachSocket", binding.plugin, t, s.plugin))
		}
		answer = binding.invoke(answer, binders, true)
		if answer == nil {
			panic(fmt.Sprintf("kernel: plugin %q binds socket %v, declared by plugin %q, with nil", binding.plugin, t, s.plugin))
		}
		binders = append(binders, binding.plugin)
	}
	if len(binders) > 0 {
		described.Binders = binders
		entries = append(entries, SocketEntry[T]{Value: answer.(T), Plugin: binders[len(binders)-1]})
	}
	if !s.optional && len(entries) == 0 {
		if s.exclusive {
			panic(fmt.Sprintf("kernel: socket %v, declared by plugin %q, has no binding", t, s.plugin))
		}
		panic(fmt.Sprintf("kernel: socket %v, declared by plugin %q, has nothing attached", t, s.plugin))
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
	// resolve takes the socket's own of bindings and attachments, each in
	// plugin order, panicking on what the socket refuses, as socket.resolve
	// says. It records in described the plugins that gave the socket its
	// values.
	resolve(bindings []socketBinding, attachments []socketAttachment, described *SocketDescription)
}

// socketBinding is one binding a plugin gives the exclusive socket of a
// type, as BindSocket takes it.
type socketBinding struct {
	socket reflect.Type
	plugin PluginName
	// bind calls the binding BindSocket took with replaced as the socket's T,
	// nil being the zero T, and answers what it answered.
	bind func(replaced any, bound, declared bool) any
}

// invoke calls b with replaced, the answer of the bindings of the plugins in
// before, b's socket declared or not, and answers what b answered. A panic of
// b panics again naming b's plugin and socket, the plugins bound before it
// and the panic's value.
func (b socketBinding) invoke(replaced any, before []PluginName, declared bool) any {
	defer b.recoverPanic(before)
	return b.bind(replaced, len(before) > 0, declared)
}

// recoverPanic, deferred around a call of b, turns its panic into one naming
// b's plugin and socket, the plugins bound before it and the panic's value.
func (b socketBinding) recoverPanic(before []PluginName) {
	recovered := recover()
	if recovered == nil {
		return
	}
	message := fmt.Sprintf("kernel: plugin %q binding %v panicked: %v", b.plugin, b.socket, recovered)
	if len(before) > 0 {
		plugins := make([]string, len(before))
		for index, plugin := range before {
			plugins[index] = fmt.Sprintf("%q", plugin)
		}
		message += ", by " + strings.Join(plugins, ", ")
	}
	panic(message)
}

// socketAttachment is one value a plugin attaches to the socket of a type,
// as AttachSocket takes it.
type socketAttachment struct {
	socket reflect.Type
	plugin PluginName
	value  any
}
