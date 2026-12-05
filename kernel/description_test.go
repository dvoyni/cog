package kernel

import (
	"reflect"
	"runtime"
	"testing"
)

type describedPosition struct{ X, Y float32 }

type describedHealth struct{ Points int32 }

type describedExclusiveSocket int32

type describedSocket int32

type undeclaredSocket int32

type describedEvent struct{ Damage int32 }

// moveDescribed is a task function, registered with RegisterTask2.
func moveDescribed(*Kernel, NoArg, Write[describedPosition], Read[describedHealth]) NoResult {
	return NoResult{}
}

// constructDescribed is a task constructor, registered with RegisterTask.
func constructDescribed(access *Access) TaskBody[NoArg, NoResult] {
	access.Read[describedHealth]()
	return func(*Kernel, NoArg) NoResult { return NoResult{} }
}

// handleDescribed is a handler, subscribed by name.
func handleDescribed(_ *Kernel, _ *Executor, in JobHandle, event describedEvent) (describedEvent, JobHandle) {
	return event, in
}

// spawnDescribedKernel spawns a kernel of two plugins registering one of
// every part a description holds, and answers it with the description its
// first plugin's Start read.
func spawnDescribedKernel(t *testing.T) (*Kernel, Description) {
	t.Helper()
	var move *Task[NoArg, NoResult]
	var handled Sub[describedEvent]
	var started Description
	first := hookPlugin{name: "first", init: func(c *Configurator) {
		c.InitResource(describedPosition{})
		c.InitResource(describedHealth{})
		c.DeclareExclusiveSocket[describedExclusiveSocket](true)
		c.BindSocket[describedExclusiveSocket](1)
		c.DeclareSocket[describedSocket](false)
		c.BindSocket[describedSocket](1)
		move = c.RegisterTask2(moveDescribed)
		c.PinToMainThread(move)
		handled = c.Subscribe(handleDescribed)
	}, start: func(k *Kernel) { started = k.Describe() }}
	second := hookPlugin{name: "second", init: func(c *Configurator) {
		c.BindSocket[describedSocket](2)
		c.BindSocketIfDeclared[undeclaredSocket](3)
		c.OverrideSocket[describedExclusiveSocket](4)
		c.WrapSocket(func(value describedSocket) describedSocket { return value })
		c.RunInBackground(c.RegisterTask(constructDescribed))
		c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
			access.Use(move)
			return func(*Kernel, NoArg) NoResult { return NoResult{} }
		})
		c.RegisterTask0(func(*Kernel, NoArg) NoResult { return NoResult{} })
		first := c.Subscribe(func(_ *Kernel, _ *Executor, in JobHandle, event describedEvent) (describedEvent, JobHandle) {
			return event, in
		})
		c.OrderSubscriptions(first, handled)
	}}
	s := NewSupervisor(nil)
	t.Cleanup(s.Quit)
	id, err := s.Spawn(nil, runtime.GOMAXPROCS(0), first, second)
	if err != nil {
		t.Fatal(err)
	}
	return s.GetKernel(id), started
}

// Each task is named after its function: moveDescribed by RegisterTask2,
// constructDescribed by its RegisterTask constructor, and the closures by
// their compiler names.
func TestDescribeTellsWhatThePluginsRegisteredInOrder(t *testing.T) {
	k, started := spawnDescribedKernel(t)
	position := reflect.TypeFor[describedPosition]()
	health := reflect.TypeFor[describedHealth]()
	want := Description{
		Plugins: []PluginName{"first", "second"},
		Resources: []ResourceDescription{
			{Type: position, Plugin: "first"},
			{Type: health, Plugin: "first"},
		},
		Sockets: []SocketDescription{
			{Type: reflect.TypeFor[describedExclusiveSocket](), Declarer: "first", Exclusive: true, Optional: true, Binders: []PluginName{"first"}, Overrider: "second"},
			{Type: reflect.TypeFor[describedSocket](), Declarer: "first", Binders: []PluginName{"first", "second"}, Wrappers: []PluginName{"second"}},
		},
		Tasks: []TaskDescription{
			{Name: "kernel.moveDescribed", Plugin: "first", Reads: []reflect.Type{health}, Writes: []reflect.Type{position}, PinnedToMainThread: true},
			{Name: "kernel.constructDescribed", Plugin: "second", Reads: []reflect.Type{health}, InBackground: true},
			{Name: "kernel.spawnDescribedKernel.func3.2", Plugin: "second", Reads: []reflect.Type{health}, Writes: []reflect.Type{position}},
			{Name: "kernel.spawnDescribedKernel.func3.3", Plugin: "second"},
		},
		Events: []EventDescription{{
			Type: reflect.TypeFor[describedEvent](),
			Handlers: []HandlerDescription{
				{Name: "kernel.spawnDescribedKernel.func3.4", Plugin: "second"},
				{Name: "kernel.handleDescribed", Plugin: "first"},
			},
			Orders: []SubscriptionOrder{{Before: 0, After: 1}},
		}},
		Contention: ContentionDescription{
			Contended: true,
			Resources: []ResourceContention{{Type: position, PairCount: 1, Writers: []int{0, 2}}},
			TaskPairs: []TaskPairContention{{First: 0, Second: 2, Resources: []reflect.Type{position}}},
		},
	}
	if got := k.Describe(); !reflect.DeepEqual(got, want) {
		t.Fatalf("Describe answered\n%s\nwant\n%s", got, want)
	}
	if !reflect.DeepEqual(started, want) {
		t.Fatalf("Describe in the first Start answered\n%s\nwant\n%s", started, want)
	}
}

func TestDescriptionStringNamesEveryPart(t *testing.T) {
	k, _ := spawnDescribedKernel(t)
	want := `plugins, in the order given to Spawn:
  first
  second
resources, each with the plugin that initialized it:
  kernel.describedPosition (first)
  kernel.describedHealth (first)
sockets, each with the plugin that declared it:
  kernel.describedExclusiveSocket (first): exclusive, optional, bound by first, overridden by second
  kernel.describedSocket (first): any number of bindings, required, bound by first, second, wrapped by second
tasks, each with the plugin that registered it and its locks, those of the tasks it uses and of its parameters folded in:
  kernel.moveDescribed (first): reads kernel.describedHealth, writes kernel.describedPosition, pinned to the main thread
  kernel.constructDescribed (second): reads kernel.describedHealth, run in the background
  kernel.spawnDescribedKernel.func3.2 (second): reads kernel.describedHealth, writes kernel.describedPosition
  kernel.spawnDescribedKernel.func3.3 (second): locks nothing
events, each with its handlers in the order they run, each with the plugin that subscribed it:
  kernel.describedEvent
    kernel.spawnDescribedKernel.func3.4 (second)
    kernel.handleDescribed (first)
    ordered: kernel.spawnDescribedKernel.func3.4 before kernel.handleDescribed
contention, the tasks that never run at the same time because one writes a resource the other reads or writes, which is how shared state works and not a defect:
  resources, the one the most task pairs contend on first, each with the tasks writing it and how many read it:
    kernel.describedPosition: 1 pair, written by kernel.moveDescribed, kernel.spawnDescribedKernel.func3.2, read by 0 tasks
  task pairs, the pair sharing the most resources first, each with the resources it contends on:
    kernel.moveDescribed and kernel.spawnDescribedKernel.func3.2: kernel.describedPosition
Which tasks a handler schedules is not told: that is code, not a declaration, so a handler may schedule any task.
`
	if got := k.Describe().String(); got != want {
		t.Fatalf("String wrote\n%s\nwant\n%s", got, want)
	}
}

func TestDescriptionStringSaysNoneOfAnEmptyPart(t *testing.T) {
	want := `plugins, in the order given to Spawn:
  none
resources, each with the plugin that initialized it:
  none
sockets, each with the plugin that declared it:
  none
tasks, each with the plugin that registered it and its locks, those of the tasks it uses and of its parameters folded in:
  none
events, each with its handlers in the order they run, each with the plugin that subscribed it:
  none
contention, the tasks that never run at the same time because one writes a resource the other reads or writes, which is how shared state works and not a defect:
  none
Which tasks a handler schedules is not told: that is code, not a declaration, so a handler may schedule any task.
`
	if got := (Description{}).String(); got != want {
		t.Fatalf("String wrote\n%s\nwant\n%s", got, want)
	}
}
