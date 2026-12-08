package kernel

import (
	"fmt"
	"slices"
	"strings"
	"testing"
)

// greeterSocket is a socket's interface; greeting implements it.
type greeterSocket interface{ Greet() string }

type greeting string

func (g greeting) Greet() string { return string(g) }

// numberSocket is a socket's value type.
type numberSocket int

// makeFiller makes a plugin filling the exclusive socket of T with value.
func makeFiller[T any](name PluginName, value T) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) { c.BindSocket(Fill(value)) }}
}

// makeAttacher makes a plugin attaching value to the socket of T.
func makeAttacher[T any](name PluginName, value T) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) { c.AttachSocket(value) }}
}

func TestBindingsResolveWhateverThePluginOrder(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var one ExclusiveSocket[greeterSocket]
	var many Socket[numberSocket]
	var gotOne string
	var gotMany []numberSocket
	consumer := hookPlugin{
		name: "consumer",
		init: func(c *Configurator) {
			one = c.DeclareExclusiveSocket[greeterSocket](false)
			many = c.DeclareSocket[numberSocket](false)
		},
		start: func(*Kernel) {
			gotOne = one.Get().Greet()
			gotMany = many.GetAll()
		},
	}
	_, err := s.Spawn(nil, 1,
		makeAttacher[numberSocket]("first", 1),
		consumer,
		makeFiller[greeterSocket]("greeterSocket", greeting("hello")),
		makeAttacher[numberSocket]("second", 2),
	)
	if err != nil {
		t.Fatal(err)
	}
	if gotOne != "hello" {
		t.Errorf("the exclusive socket answers %q, want hello", gotOne)
	}
	if !slices.Equal(gotMany, []numberSocket{1, 2}) {
		t.Errorf("the socket answers %v, want [1 2] in plugin order", gotMany)
	}
}

func TestOptionalSocketsMayStayUnbound(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var one ExclusiveSocket[greeterSocket]
	var many Socket[numberSocket]
	started := false
	_, err := s.Spawn(nil, 1, hookPlugin{
		name: "consumer",
		init: func(c *Configurator) {
			one = c.DeclareExclusiveSocket[greeterSocket](true)
			many = c.DeclareSocket[numberSocket](true)
		},
		start: func(*Kernel) {
			started = true
			if one.Get() != nil {
				t.Errorf("an unbound optional exclusive socket answers %v, want nil", one.Get())
			}
			if len(many.GetAll()) != 0 {
				t.Errorf("an unbound optional socket answers %v", many.GetAll())
			}
		},
	})
	if err != nil || !started {
		t.Fatalf("Spawn answered %v, started %v", err, started)
	}
}

func TestGetBeforeTheBindingsResolvePanics(t *testing.T) {
	for _, test := range []struct {
		name string
		get  func(c *Configurator)
	}{
		{"exclusive", func(c *Configurator) { c.DeclareExclusiveSocket[greeterSocket](true).Get() }},
		{"multiple", func(c *Configurator) { c.DeclareSocket[numberSocket](true).GetAll() }},
		{"entries", func(c *Configurator) { c.DeclareSocket[numberSocket](true).Entries() }},
	} {
		t.Run(test.name, func(t *testing.T) {
			expectPanicSaying(t, "read in Init", func() {
				s := NewSupervisor(nil)
				t.Cleanup(s.Terminate)
				s.Spawn(nil, 1, hookPlugin{name: "consumer", init: test.get})
			})
		})
	}
}

func TestSocketCompositionErrorsPanic(t *testing.T) {
	declare := func(name PluginName, optional bool) hookPlugin {
		return hookPlugin{name: name, init: func(c *Configurator) {
			c.DeclareExclusiveSocket[greeterSocket](optional)
			c.DeclareSocket[numberSocket](true)
		}}
	}
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    []string
	}{
		{"declared twice", []Plugin{declare("a", true), declare("b", true)},
			[]string{"kernel.greeterSocket", "declared twice", `"a"`, `"b"`}},
		{"an exclusive socket filled twice", []Plugin{
			declare("consumer", false), makeFiller[greeterSocket]("one", greeting("1")), makeFiller[greeterSocket]("two", greeting("2")),
		}, []string{`plugin "two" binding kernel.greeterSocket panicked: the socket is already bound, by "one"`}},
		{"an exclusive socket filled over two bindings", []Plugin{
			declare("consumer", false), makeFiller[greeterSocket]("one", greeting("1")), makeWrapper("two", nil), makeFiller[greeterSocket]("three", greeting("3")),
		}, []string{`plugin "three" binding kernel.greeterSocket panicked: the socket is already bound, by "one", "two"`}},
		{"an exclusive socket unbound", []Plugin{declare("consumer", false)},
			[]string{"kernel.greeterSocket", `"consumer"`, "no binding"}},
		{"a socket with nothing attached", []Plugin{hookPlugin{name: "consumer", init: func(c *Configurator) {
			c.DeclareSocket[numberSocket](false)
		}}}, []string{"kernel.numberSocket", `"consumer"`, "nothing attached"}},
		{"a nil value attached", []Plugin{declare("consumer", true), makeAttacher[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
		{"a nil value attached to a socket nobody declares", []Plugin{makeAttacher[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
		{"an attachment to an exclusive socket", []Plugin{declare("consumer", true), makeAttacher[greeterSocket]("attacher", greeting("1"))},
			[]string{`"attacher"`, "kernel.greeterSocket", `"consumer"`, "exclusive"}},
		{"a nil binding", []Plugin{declare("consumer", true), hookPlugin{name: "nil", init: func(c *Configurator) { c.BindSocket[greeterSocket](nil) }}},
			[]string{`"nil"`, "kernel.greeterSocket", "nil binding"}},
		{"a binding of a socket taking any number of values", []Plugin{declare("consumer", true), makeFiller[numberSocket]("binder", 1)},
			[]string{"kernel.numberSocket", `"binder"`, `"consumer"`, "any number of values"}},
		{"a binding answering nil", []Plugin{declare("consumer", true), makeFiller[greeterSocket]("binder", greeting("hello")), hookPlugin{name: "emptying", init: func(c *Configurator) {
			c.BindSocket(func(greeterSocket, bool, bool) greeterSocket { return nil })
		}}}, []string{`"emptying"`, "kernel.greeterSocket", `"consumer"`, "with nil"}},
		{"a binding panicking with nothing bound before it", []Plugin{declare("consumer", true), hookPlugin{name: "failing", init: func(c *Configurator) {
			c.BindSocket(func(greeterSocket, bool, bool) greeterSocket { panic("no overlay") })
		}}}, []string{`kernel: plugin "failing" binding kernel.greeterSocket panicked: no overlay`}},
		{"a binding of a socket nobody declares panicking", []Plugin{hookPlugin{name: "failing", init: func(c *Configurator) {
			c.BindSocket(func(greeterSocket, bool, bool) greeterSocket { panic("no overlay") })
		}}}, []string{`kernel: plugin "failing" binding kernel.greeterSocket panicked: no overlay`}},
	} {
		t.Run(test.name, func(t *testing.T) {
			expectPanicSaying(t, strings.Join(test.want, "\x00"), func() {
				s := NewSupervisor(nil)
				t.Cleanup(s.Terminate)
				s.Spawn(nil, 1, test.plugins...)
			})
		})
	}
}

func TestAnAttachmentToASocketNobodyDeclaresIsDropped(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	id, err := s.Spawn(nil, 1, makeAttacher[greeterSocket]("stray", greeting("hello")))
	if err != nil {
		t.Fatal(err)
	}
	if sockets := s.GetKernel(id).Describe().Sockets; len(sockets) != 0 {
		t.Errorf("the kernel describes sockets %v, want none", sockets)
	}
}

func TestEntriesAnswerEachAttachmentWithItsPluginInPluginOrder(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var many Socket[greeterSocket]
	var got []SocketEntry[greeterSocket]
	var values []greeterSocket
	_, err := s.Spawn(nil, 1,
		makeAttacher[greeterSocket]("first", greeting("hello")),
		hookPlugin{
			name: "consumer",
			init: func(c *Configurator) { many = c.DeclareSocket[greeterSocket](false) },
			start: func(*Kernel) {
				got = many.Entries()
				values = many.GetAll()
			},
		},
		makeAttacher[greeterSocket]("second", greeting("again")),
	)
	if err != nil {
		t.Fatal(err)
	}
	want := []SocketEntry[greeterSocket]{
		{Value: greeting("hello"), Plugin: "first"},
		{Value: greeting("again"), Plugin: "second"},
	}
	if !slices.Equal(got, want) {
		t.Errorf("the socket's entries are %v, want %v", got, want)
	}
	if !slices.Equal(values, []greeterSocket{want[0].Value, want[1].Value}) {
		t.Errorf("GetAll answers %v, not the entries' values %v", values, want)
	}
}

func TestReadingASocketAllocatesNothing(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var one ExclusiveSocket[greeterSocket]
	var many Socket[numberSocket]
	_, err := s.Spawn(nil, 1,
		makeFiller[greeterSocket]("greeter", greeting("hello")),
		makeAttacher[numberSocket]("number", 1),
		hookPlugin{
			name: "consumer",
			init: func(c *Configurator) {
				one = c.DeclareExclusiveSocket[greeterSocket](false)
				many = c.DeclareSocket[numberSocket](false)
			},
			start: func(*Kernel) {
				for _, test := range []struct {
					name string
					read func()
				}{
					{"Get", func() { one.Get() }},
					{"GetAll", func() { many.GetAll() }},
					{"Entries", func() { many.Entries() }},
				} {
					if got := testing.AllocsPerRun(100, test.read); got != 0 {
						t.Errorf("%s allocates %v times, want none", test.name, got)
					}
				}
			},
		},
	)
	if err != nil {
		t.Fatal(err)
	}
}

// wrappingGreeting is a greeting a binding put in front of the one it
// replaced, which it delegates to.
type wrappingGreeting struct {
	replaced greeterSocket
	by       string
}

func (g wrappingGreeting) Greet() string { return g.by + "(" + g.replaced.Greet() + ")" }

// bindingCall is what one call of a binding was handed.
type bindingCall struct {
	replaced        greeterSocket
	bound, declared bool
}

// makeWrapper makes a plugin binding greeterSocket: it puts a
// wrappingGreeting by name in front of what it replaces, or fills the socket
// with a greeting of its name when nothing is bound, and records each call in
// calls when calls is not nil.
func makeWrapper(name PluginName, calls *[]bindingCall) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) {
		c.BindSocket(func(replaced greeterSocket, bound, declared bool) greeterSocket {
			if calls != nil {
				*calls = append(*calls, bindingCall{replaced: replaced, bound: bound, declared: declared})
			}
			if !bound {
				return greeting(name)
			}
			return wrappingGreeting{replaced: replaced, by: string(name)}
		})
	}}
}

func TestBindingsChainInPluginOrderWhereverTheDeclarerIsListed(t *testing.T) {
	for _, test := range []struct {
		name     string
		plugins  []Plugin
		declarer int
		want     string
		binders  []PluginName
	}{
		{"a filling", []Plugin{makeFiller[greeterSocket]("system", greeting("system"))}, 0, "system", []PluginName{"system"}},
		{"a wrapper after a filling", []Plugin{makeFiller[greeterSocket]("system", greeting("system")), makeWrapper("wrapper", nil)}, 0, "wrapper(system)", []PluginName{"system", "wrapper"}},
		{"a wrapper after a filling, the declarer last", []Plugin{makeFiller[greeterSocket]("system", greeting("system")), makeWrapper("wrapper", nil)}, 2, "wrapper(system)", []PluginName{"system", "wrapper"}},
		{"two wrappers after a filling", []Plugin{makeFiller[greeterSocket]("system", greeting("system")), makeWrapper("inner", nil), makeWrapper("outer", nil)}, 1, "outer(inner(system))", []PluginName{"system", "inner", "outer"}},
		{"two wrappers filling an unbound socket", []Plugin{makeWrapper("inner", nil), makeWrapper("outer", nil)}, 0, "outer(inner)", []PluginName{"inner", "outer"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := NewSupervisor(nil)
			t.Cleanup(s.Terminate)
			var one ExclusiveSocket[greeterSocket]
			var got string
			consumer := hookPlugin{
				name:  "consumer",
				init:  func(c *Configurator) { one = c.DeclareExclusiveSocket[greeterSocket](false) },
				start: func(*Kernel) { got = one.Get().Greet() },
			}
			plugins := slices.Insert(slices.Clone(test.plugins), test.declarer, Plugin(consumer))
			id, err := s.Spawn(nil, 1, plugins...)
			if err != nil {
				t.Fatal(err)
			}
			if got != test.want {
				t.Errorf("the socket answers %q, want %q", got, test.want)
			}
			if binders := s.GetKernel(id).Describe().Sockets[0].Binders; !slices.Equal(binders, test.binders) {
				t.Errorf("the socket is described bound by %v, want %v", binders, test.binders)
			}
		})
	}
}

func TestABindingIsHandedWhatItReplaces(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    bindingCall
	}{
		{"a filling", []Plugin{makeFiller[greeterSocket]("system", greeting("system"))}, bindingCall{replaced: greeting("system"), bound: true, declared: true}},
		{"nothing bound", nil, bindingCall{declared: true}},
		{"the answer of the wrapper before it", []Plugin{makeWrapper("inner", nil)}, bindingCall{replaced: greeting("inner"), bound: true, declared: true}},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := NewSupervisor(nil)
			t.Cleanup(s.Terminate)
			var calls []bindingCall
			consumer := hookPlugin{name: "consumer", init: func(c *Configurator) { c.DeclareExclusiveSocket[greeterSocket](true) }}
			plugins := append([]Plugin{consumer}, test.plugins...)
			if _, err := s.Spawn(nil, 1, append(plugins, makeWrapper("wrapper", &calls))...); err != nil {
				t.Fatal(err)
			}
			if !slices.Equal(calls, []bindingCall{test.want}) {
				t.Errorf("the binding was called with %v, want once with %v", calls, test.want)
			}
		})
	}
}

func TestABindingOfASocketNobodyDeclaresIsCalledUndeclared(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var calls []bindingCall
	if _, err := s.Spawn(nil, 1, makeWrapper("stray", &calls)); err != nil {
		t.Fatal(err)
	}
	if want := []bindingCall{{}}; !slices.Equal(calls, want) {
		t.Errorf("the binding was called with %v, want once with %v", calls, want)
	}
}

func TestFillsOfASocketNobodyDeclaresAreDropped(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	if _, err := s.Spawn(nil, 1, makeFiller[greeterSocket]("one", greeting("1")), makeFiller[greeterSocket]("two", greeting("2"))); err != nil {
		t.Fatal(err)
	}
}

// expectPanicSaying runs f and fails unless it panics with a message
// containing every part of want, the parts split by NUL.
func expectPanicSaying(t *testing.T, want string, f func()) {
	t.Helper()
	defer func() {
		t.Helper()
		message := fmt.Sprint(recover())
		for _, part := range strings.Split(want, "\x00") {
			if !strings.Contains(message, part) {
				t.Fatalf("panicked with %q, want it to say %q", message, part)
			}
		}
	}()
	f()
}
