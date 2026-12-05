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

// binder is a plugin binding value to the socket of T.
func binder[T any](name PluginName, value T) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) { c.BindSocket[T](value) }}
}

// makeBinderIfDeclared makes a plugin binding value to the socket of T with
// BindSocketIfDeclared.
func makeBinderIfDeclared[T any](name PluginName, value T) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) { c.BindSocketIfDeclared[T](value) }}
}

func TestBindingsResolveWhateverThePluginOrder(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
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
		binder[numberSocket]("first", 1),
		consumer,
		binder[greeterSocket]("greeterSocket", greeting("hello")),
		binder[numberSocket]("second", 2),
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
	t.Cleanup(s.Quit)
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
				t.Cleanup(s.Quit)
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
		{"two bindings of an exclusive socket", []Plugin{
			declare("consumer", false), binder[greeterSocket]("one", greeting("1")), binder[greeterSocket]("two", greeting("2")),
		}, []string{"kernel.greeterSocket", "2 bindings", `"one"`, `"two"`}},
		{"an exclusive socket unbound", []Plugin{declare("consumer", false)},
			[]string{"kernel.greeterSocket", `"consumer"`, "no binding"}},
		{"a socket unbound", []Plugin{hookPlugin{name: "consumer", init: func(c *Configurator) {
			c.DeclareSocket[numberSocket](false)
		}}}, []string{"kernel.numberSocket", `"consumer"`, "no binding"}},
		{"a binding nobody declares", []Plugin{declare("consumer", true), binder[string]("stray", "x")},
			[]string{`"stray"`, "string", "no plugin declares"}},
		{"a nil binding", []Plugin{declare("consumer", true), binder[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
		{"a nil binding if declared", []Plugin{declare("consumer", true), makeBinderIfDeclared[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
		{"a nil binding if declared, of a socket nobody declares", []Plugin{makeBinderIfDeclared[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
		{"two bindings if declared of an exclusive socket", []Plugin{
			declare("consumer", false), makeBinderIfDeclared[greeterSocket]("one", greeting("1")), makeBinderIfDeclared[greeterSocket]("two", greeting("2")),
		}, []string{"kernel.greeterSocket", "2 bindings", `"one"`, `"two"`}},
	} {
		t.Run(test.name, func(t *testing.T) {
			expectPanicSaying(t, strings.Join(test.want, "\x00"), func() {
				s := NewSupervisor(nil)
				t.Cleanup(s.Quit)
				s.Spawn(nil, 1, test.plugins...)
			})
		})
	}
}

func TestABindingIfDeclaredOfASocketNobodyDeclaresIsDropped(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
	if _, err := s.Spawn(nil, 1, makeBinderIfDeclared[greeterSocket]("stray", greeting("hello"))); err != nil {
		t.Fatal(err)
	}
}

func TestEntriesAnswerEachBindingWithItsPluginInPluginOrderAsTheWrapsAnswerIt(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
	var many Socket[greeterSocket]
	var got []SocketEntry[greeterSocket]
	var values []greeterSocket
	_, err := s.Spawn(nil, 1,
		binder[greeterSocket]("first", greeting("hello")),
		hookPlugin{
			name: "consumer",
			init: func(c *Configurator) { many = c.DeclareSocket[greeterSocket](false) },
			start: func(*Kernel) {
				got = many.Entries()
				values = many.GetAll()
			},
		},
		wrapper("outer"),
		makeBinderIfDeclared[greeterSocket]("second", greeting("again")),
	)
	if err != nil {
		t.Fatal(err)
	}
	want := []SocketEntry[greeterSocket]{
		{Value: wrappedGreeting{inner: greeting("hello"), by: "outer"}, Plugin: "first"},
		{Value: wrappedGreeting{inner: greeting("again"), by: "outer"}, Plugin: "second"},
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
	t.Cleanup(s.Quit)
	var one ExclusiveSocket[greeterSocket]
	var many Socket[numberSocket]
	_, err := s.Spawn(nil, 1,
		binder[greeterSocket]("greeter", greeting("hello")),
		makeBinderIfDeclared[numberSocket]("number", 1),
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

// wrappedGreeting is a greeting a wrap put in front of another, which it
// delegates to.
type wrappedGreeting struct {
	inner greeterSocket
	by    string
}

func (g wrappedGreeting) Greet() string { return g.by + "(" + g.inner.Greet() + ")" }

// wrapper is a plugin wrapping each binding of greeterSocket in a
// wrappedGreeting by name.
func wrapper(name PluginName) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) {
		c.WrapSocket[greeterSocket](func(bound greeterSocket) greeterSocket {
			return wrappedGreeting{inner: bound, by: string(name)}
		})
	}}
}

func TestEachBindingIsWrappedByEveryWrapInPluginOrderWhateverWhereTheBinderIsListed(t *testing.T) {
	for _, test := range []struct {
		name      string
		exclusive bool
		want      []string
	}{
		{"exclusive", true, []string{"outer(inner(hello))"}},
		{"multiple", false, []string{"outer(inner(hello))", "outer(inner(again))"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := NewSupervisor(nil)
			t.Cleanup(s.Quit)
			var got []string
			var one ExclusiveSocket[greeterSocket]
			var many Socket[greeterSocket]
			consumer := hookPlugin{
				name: "consumer",
				init: func(c *Configurator) {
					if test.exclusive {
						one = c.DeclareExclusiveSocket[greeterSocket](false)
					} else {
						many = c.DeclareSocket[greeterSocket](false)
					}
				},
				start: func(*Kernel) {
					if test.exclusive {
						got = append(got, one.Get().Greet())
						return
					}
					for _, greeter := range many.GetAll() {
						got = append(got, greeter.Greet())
					}
				},
			}
			plugins := []Plugin{wrapper("inner"), consumer, binder[greeterSocket]("first", greeting("hello")), wrapper("outer")}
			if !test.exclusive {
				plugins = append(plugins, binder[greeterSocket]("second", greeting("again")))
			}
			if _, err := s.Spawn(nil, 1, plugins...); err != nil {
				t.Fatal(err)
			}
			if !slices.Equal(got, test.want) {
				t.Errorf("the socket answers %q, want %q", got, test.want)
			}
		})
	}
}

func TestWrapCompositionErrorsPanic(t *testing.T) {
	declare := hookPlugin{name: "consumer", init: func(c *Configurator) { c.DeclareExclusiveSocket[greeterSocket](true) }}
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    []string
	}{
		{"a nil wrap", []Plugin{declare, hookPlugin{name: "nil", init: func(c *Configurator) { c.WrapSocket[greeterSocket](nil) }}},
			[]string{`"nil"`, "kernel.greeterSocket", "nil wrap"}},
		{"a wrap of a socket nobody declares", []Plugin{declare, hookPlugin{name: "stray", init: func(c *Configurator) {
			c.WrapSocket[numberSocket](func(n numberSocket) numberSocket { return n })
		}}}, []string{`"stray"`, "kernel.numberSocket", "no plugin declares"}},
		{"a wrap answering nil", []Plugin{declare, binder[greeterSocket]("binder", greeting("hello")), hookPlugin{name: "emptying", init: func(c *Configurator) {
			c.WrapSocket[greeterSocket](func(greeterSocket) greeterSocket { return nil })
		}}}, []string{`"emptying"`, "kernel.greeterSocket", `"binder"`, "in nil"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			expectPanicSaying(t, strings.Join(test.want, "\x00"), func() {
				s := NewSupervisor(nil)
				t.Cleanup(s.Quit)
				s.Spawn(nil, 1, test.plugins...)
			})
		})
	}
}

func TestAWrapOfAnUnboundOptionalSocketLeavesItUnbound(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
	var one ExclusiveSocket[greeterSocket]
	_, err := s.Spawn(nil, 1, wrapper("wrapper"), hookPlugin{
		name: "consumer",
		init: func(c *Configurator) { one = c.DeclareExclusiveSocket[greeterSocket](true) },
		start: func(*Kernel) {
			if one.Get() != nil {
				t.Errorf("the wrapped unbound socket answers %v, want nil", one.Get())
			}
		},
	})
	if err != nil {
		t.Fatal(err)
	}
}

// makeOverrider makes a plugin overriding the socket of T with value.
func makeOverrider[T any](name PluginName, value T) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) { c.OverrideSocket[T](value) }}
}

func TestTheDeclarerOfAnOverriddenSocketGetsTheOverride(t *testing.T) {
	for _, test := range []struct {
		name string
		// before are the plugins listed before the override.
		before []Plugin
		want   string
	}{
		{"filling a socket nothing else binds", nil, "override"},
		{"replacing a binding listed before it", []Plugin{binder[greeterSocket]("system", greeting("system"))}, "override"},
		{"replacing every binding listed before it", []Plugin{
			binder[greeterSocket]("system", greeting("system")), binder[greeterSocket]("other", greeting("other")),
		}, "override"},
		{"replacing a binding made if declared", []Plugin{makeBinderIfDeclared[greeterSocket]("system", greeting("system"))}, "override"},
		{"wrapped as a binding is", []Plugin{wrapper("inner"), binder[greeterSocket]("system", greeting("system"))}, "inner(override)"},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := NewSupervisor(nil)
			t.Cleanup(s.Quit)
			var one ExclusiveSocket[greeterSocket]
			var got string
			consumer := hookPlugin{
				name:  "consumer",
				init:  func(c *Configurator) { one = c.DeclareExclusiveSocket[greeterSocket](false) },
				start: func(*Kernel) { got = one.Get().Greet() },
			}
			plugins := append(test.before, makeOverrider[greeterSocket]("override", greeting("override")), consumer)
			if _, err := s.Spawn(nil, 1, plugins...); err != nil {
				t.Fatal(err)
			}
			if got != test.want {
				t.Errorf("the socket answers %q, want %q", got, test.want)
			}
		})
	}
}

func TestOverrideCompositionErrorsPanic(t *testing.T) {
	declare := hookPlugin{name: "consumer", init: func(c *Configurator) {
		c.DeclareExclusiveSocket[greeterSocket](true)
		c.DeclareSocket[numberSocket](true)
	}}
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    []string
	}{
		{"two overrides", []Plugin{
			declare, makeOverrider[greeterSocket]("one", greeting("1")), makeOverrider[greeterSocket]("two", greeting("2")),
		}, []string{"kernel.greeterSocket", "overridden twice", `"one"`, `"two"`}},
		{"a binding listed after an override", []Plugin{
			declare, makeOverrider[greeterSocket]("override", greeting("1")), binder[greeterSocket]("late", greeting("2")),
		}, []string{"kernel.greeterSocket", `"late"`, "after", `"override"`}},
		{"a binding if declared listed after an override", []Plugin{
			declare, makeOverrider[greeterSocket]("override", greeting("1")), makeBinderIfDeclared[greeterSocket]("late", greeting("2")),
		}, []string{"kernel.greeterSocket", `"late"`, "after", `"override"`}},
		{"an override of a socket taking many bindings", []Plugin{declare, makeOverrider[numberSocket]("override", 1)},
			[]string{"kernel.numberSocket", `"override"`, `"consumer"`, "any number of bindings"}},
		{"an override of a socket nobody declares", []Plugin{declare, makeOverrider[string]("stray", "x")},
			[]string{`"stray"`, "string", "no plugin declares"}},
		{"a nil override", []Plugin{declare, makeOverrider[greeterSocket]("nil", nil)},
			[]string{`"nil"`, "nil", "kernel.greeterSocket"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			expectPanicSaying(t, strings.Join(test.want, "\x00"), func() {
				s := NewSupervisor(nil)
				t.Cleanup(s.Quit)
				s.Spawn(nil, 1, test.plugins...)
			})
		})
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
