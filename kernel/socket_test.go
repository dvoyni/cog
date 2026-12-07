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

func TestEntriesAnswerEachBindingWithItsPluginInPluginOrder(t *testing.T) {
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
		makeBinderIfDeclared[greeterSocket]("second", greeting("again")),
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

// overridingGreeting is a greeting an override put in front of the one it
// replaced, which it delegates to.
type overridingGreeting struct {
	replaced greeterSocket
	by       string
}

func (g overridingGreeting) Greet() string { return g.by + "(" + g.replaced.Greet() + ")" }

// overriderCall is what one call of an override was handed.
type overriderCall struct {
	replaced        greeterSocket
	bound, declared bool
}

// makeOverrider makes a plugin overriding greeterSocket: it puts an
// overridingGreeting by name in front of what it replaces, or fills the
// socket with a greeting of its name when nothing is bound, and records each
// call in calls when calls is not nil.
func makeOverrider(name PluginName, calls *[]overriderCall) hookPlugin {
	return hookPlugin{name: name, init: func(c *Configurator) {
		c.OverrideSocket[greeterSocket](func(replaced greeterSocket, bound, declared bool) greeterSocket {
			if calls != nil {
				*calls = append(*calls, overriderCall{replaced: replaced, bound: bound, declared: declared})
			}
			if !bound {
				return greeting(name)
			}
			return overridingGreeting{replaced: replaced, by: string(name)}
		})
	}}
}

func TestOverridesChainInPluginOrderWhereverTheBinderIsListed(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    string
	}{
		{"one override, the binder before it", []Plugin{binder[greeterSocket]("system", greeting("system")), makeOverrider("override", nil)}, "override(system)"},
		{"one override, the binder after it", []Plugin{makeOverrider("override", nil), binder[greeterSocket]("system", greeting("system"))}, "override(system)"},
		{"one override of a binding made if declared", []Plugin{makeBinderIfDeclared[greeterSocket]("system", greeting("system")), makeOverrider("override", nil)}, "override(system)"},
		{"two overrides around the binder", []Plugin{makeOverrider("inner", nil), binder[greeterSocket]("system", greeting("system")), makeOverrider("outer", nil)}, "outer(inner(system))"},
		{"two overrides filling an unbound socket", []Plugin{makeOverrider("inner", nil), makeOverrider("outer", nil)}, "outer(inner)"},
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
			if _, err := s.Spawn(nil, 1, append([]Plugin{consumer}, test.plugins...)...); err != nil {
				t.Fatal(err)
			}
			if got != test.want {
				t.Errorf("the socket answers %q, want %q", got, test.want)
			}
		})
	}
}

func TestAnOverrideIsHandedWhatItReplaces(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins []Plugin
		want    overriderCall
	}{
		{"a binding", []Plugin{binder[greeterSocket]("system", greeting("system"))}, overriderCall{replaced: greeting("system"), bound: true, declared: true}},
		{"nothing bound", nil, overriderCall{declared: true}},
		{"the answer of the override before it", []Plugin{makeOverrider("inner", nil)}, overriderCall{replaced: greeting("inner"), bound: true, declared: true}},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := NewSupervisor(nil)
			t.Cleanup(s.Quit)
			var calls []overriderCall
			consumer := hookPlugin{name: "consumer", init: func(c *Configurator) { c.DeclareExclusiveSocket[greeterSocket](true) }}
			plugins := append([]Plugin{consumer}, test.plugins...)
			if _, err := s.Spawn(nil, 1, append(plugins, makeOverrider("override", &calls))...); err != nil {
				t.Fatal(err)
			}
			if !slices.Equal(calls, []overriderCall{test.want}) {
				t.Errorf("the override was called with %v, want once with %v", calls, test.want)
			}
		})
	}
}

func TestAnOverrideOfASocketNobodyDeclaresIsCalledUndeclared(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
	var calls []overriderCall
	if _, err := s.Spawn(nil, 1, makeOverrider("stray", &calls)); err != nil {
		t.Fatal(err)
	}
	if want := []overriderCall{{}}; !slices.Equal(calls, want) {
		t.Errorf("the override was called with %v, want once with %v", calls, want)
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
		{"a nil override", []Plugin{declare, hookPlugin{name: "nil", init: func(c *Configurator) { c.OverrideSocket[greeterSocket](nil) }}},
			[]string{`"nil"`, "kernel.greeterSocket", "nil override"}},
		{"an override of a socket taking many bindings", []Plugin{declare, hookPlugin{name: "override", init: func(c *Configurator) {
			c.OverrideSocket[numberSocket](func(n numberSocket, _, _ bool) numberSocket { return n })
		}}}, []string{"kernel.numberSocket", `"override"`, `"consumer"`, "any number of bindings"}},
		{"an override answering nil", []Plugin{declare, binder[greeterSocket]("binder", greeting("hello")), hookPlugin{name: "emptying", init: func(c *Configurator) {
			c.OverrideSocket[greeterSocket](func(greeterSocket, bool, bool) greeterSocket { return nil })
		}}}, []string{`"emptying"`, "kernel.greeterSocket", `"consumer"`, "with nil"}},
		{"two bindings of an overridden exclusive socket", []Plugin{
			declare, binder[greeterSocket]("one", greeting("1")), binder[greeterSocket]("two", greeting("2")), makeOverrider("override", nil),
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
