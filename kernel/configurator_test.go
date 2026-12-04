package kernel

import (
	"reflect"
	"strings"
	"testing"
)

type position struct{ X, Y float32 }

type backend interface{ Name() string }

func newTestConfigurator() *Configurator {
	return &Configurator{kernel: newKernel(NewSupervisor(nil), 7, nil, 1, nil)}
}

func TestConfiguratorID(t *testing.T) {
	if got := newTestConfigurator().ID(); got != 7 {
		t.Fatalf("ID answered %d, want 7", got)
	}
}

func TestConfiguratorLoggerIsTheKernelsLogger(t *testing.T) {
	var initLogger *Logger
	k, _ := spawnTestKernel(t, func(c *Configurator) { initLogger = c.Logger() })
	if initLogger == nil || initLogger != k.Logger() {
		t.Fatalf("Configurator.Logger answered %p in Init, want the kernel's, %p", initLogger, k.Logger())
	}
}

func TestResourceAnswersInitializedValue(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{X: 1, Y: 2})
	got, ok := c.Resource[position]()
	if !ok || got != (position{X: 1, Y: 2}) {
		t.Fatalf("Resource answered %v, %v", got, ok)
	}
}

func TestResourceOfEmptyInterface(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource[backend](nil)
	got, ok := c.Resource[backend]()
	if !ok || got != nil {
		t.Fatalf("Resource answered %v, %v, want nil, true", got, ok)
	}
}

func TestResourceNotInitializedFails(t *testing.T) {
	if _, ok := newTestConfigurator().Resource[position](); ok {
		t.Fatal("Resource of an uninitialized type answered true")
	}
}

func TestInitResourceTwicePanics(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{})
	expectPanic(t, "initializing a resource twice", func() { c.InitResource(position{}) })
}

type hit struct{ Damage int32 }

// handlerNamed returns a handler that appends name to order when it runs.
func handlerNamed(order *[]string, name string) SubscriptionFunc[hit] {
	return func(k *Kernel, ex *Executor, in JobHandle, event hit) (hit, JobHandle) {
		*order = append(*order, name)
		return event, in
	}
}

// publishHit spawns a kernel subscribing as subscribe does, publishes a hit
// into it, and answers the order its handlers ran in.
func publishHit(t *testing.T, subscribe func(c *Configurator, order *[]string)) string {
	var order []string
	k, _ := spawnTestKernel(t, func(c *Configurator) { subscribe(c, &order) })
	k.Publish(hit{})
	return strings.Join(order, "")
}

func TestSubscriptionsKeepSubscriptionOrder(t *testing.T) {
	got := publishHit(t, func(c *Configurator, order *[]string) {
		c.Subscribe(handlerNamed(order, "a"))
		c.Subscribe(handlerNamed(order, "b"))
		c.Subscribe(handlerNamed(order, "c"))
	})
	if got != "abc" {
		t.Fatalf("handlers ran %q, want abc", got)
	}
}

func TestOrderSubscriptionsReorders(t *testing.T) {
	got := publishHit(t, func(c *Configurator, order *[]string) {
		a := c.Subscribe(handlerNamed(order, "a"))
		b := c.Subscribe(handlerNamed(order, "b"))
		cc := c.Subscribe(handlerNamed(order, "c"))
		c.OrderSubscriptions(cc, a) // c before a
		c.OrderSubscriptions(b, cc) // b before c
	})
	if got != "bca" {
		t.Fatalf("handlers ran %q, want bca", got)
	}
}

func expectPanic(t *testing.T, what string, f func()) {
	t.Helper()
	defer func() {
		if recover() == nil {
			t.Fatalf("%s did not panic", what)
		}
	}()
	f()
}

func TestOrderSubscriptionsCyclePanics(t *testing.T) {
	expectPanic(t, "a cycle", func() {
		publishHit(t, func(c *Configurator, order *[]string) {
			a := c.Subscribe(handlerNamed(order, "a"))
			b := c.Subscribe(handlerNamed(order, "b"))
			c.OrderSubscriptions(a, b)
			c.OrderSubscriptions(b, a)
		})
	})
}

func TestOrderSubscriptionsZeroSubPanics(t *testing.T) {
	c := newTestConfigurator()
	var order []string
	a := c.Subscribe(handlerNamed(&order, "a"))
	expectPanic(t, "ordering a zero Sub", func() { c.OrderSubscriptions(a, Sub[hit]{}) })
}

func TestSubscribeNotPlainOldDataPanics(t *testing.T) {
	c := newTestConfigurator()
	type named struct{ Name string }
	expectPanic(t, "a string event", func() {
		c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, event named) (named, JobHandle) { return event, in })
	})
}

func TestSubscribeNilHandlerPanics(t *testing.T) {
	expectPanic(t, "a nil handler", func() { newTestConfigurator().Subscribe[hit](nil) })
}

type health struct{ Points int32 }

type damageArg struct{ Amount int32 }

// registerDamage registers a task writing health and reading position.
func registerDamage(c *Configurator) *Task[damageArg, health] {
	return c.RegisterTask(func(access *Access) TaskBody[damageArg, health] {
		hp := access.Write[health]()
		pos := access.Read[position]()
		return func(k *Kernel, arg damageArg) health {
			h := hp.Get()
			h.Points -= arg.Amount + int32(pos.Get().X)
			hp.Set(h)
			return h
		}
	})
}

func nothing(access *Access) TaskBody[NoArg, NoResult] {
	return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
}

func TestRegisterTaskBindsResources(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{X: 1})
	c.InitResource(health{Points: 10})
	task := registerDamage(c)
	if got := task.run(c.kernel, damageArg{Amount: 3}); got.Points != 6 {
		t.Fatalf("task answered %d points, want 6", got.Points)
	}
	if got, _ := c.Resource[health](); got.Points != 6 {
		t.Fatalf("resource holds %d points after the task, want 6", got.Points)
	}
}

func TestRegisterTaskBuildsLockMasks(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{}) // resource 0, read
	c.InitResource(health{})   // resource 1, written
	task := registerDamage(c)
	if len(task.locks.reads) != 1 || task.locks.reads[0] != 0b01 || task.locks.writes[0] != 0b10 {
		t.Fatalf("masks are reads %b writes %b, want 01 and 10", task.locks.reads, task.locks.writes)
	}
}

func copyPosition(k *Kernel, arg NoArg, pos Read[position], hp Write[health]) NoResult {
	hp.Set(health{Points: int32(pos.Get().X)})
	return NoResult{}
}

func TestRegisterTaskNDeclaresItsParameters(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{X: 2}) // resource 0, read
	c.InitResource(health{})       // resource 1, written
	task := c.RegisterTask2(copyPosition)
	if task.locks.reads[0] != 0b01 || task.locks.writes[0] != 0b10 {
		t.Fatalf("masks are reads %b writes %b, want 01 and 10", task.locks.reads, task.locks.writes)
	}
	task.run(c.kernel, NoArg{})
	if got, _ := c.Resource[health](); got.Points != 2 {
		t.Fatalf("resource holds %d points, want 2", got.Points)
	}
	expectPanic(t, "a nil task function", func() { c.RegisterTask0[NoArg, NoResult](nil) })
}

func TestRegisterTaskReadAndWriteIsWrite(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(health{})
	task := c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Read[health]()
		access.Write[health]()
		access.Read[health]()
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	if task.locks.reads[0] != 0 || task.locks.writes[0] != 1 {
		t.Fatalf("masks are reads %b writes %b, want 0 and 1", task.locks.reads, task.locks.writes)
	}
}

func TestRegisterTaskLockingNothing(t *testing.T) {
	task := newTestConfigurator().RegisterTask(nothing)
	if len(task.locks.reads) != 0 || len(task.locks.writes) != 0 {
		t.Fatal("a task locking nothing has lock masks")
	}
}

func TestRegisterTaskHighResourceGrowsMasks(t *testing.T) {
	c := newTestConfigurator()
	c.kernel.resources[reflect.TypeFor[health]()] = &resource{index: 130, value: &health{}}
	task := c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Read[health]()
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	if len(task.locks.reads) != 3 || task.locks.reads[2] != 1<<2 {
		t.Fatalf("masks are reads %b, want bit 2 of word 2", task.locks.reads)
	}
}

func TestRegisterTaskPanics(t *testing.T) {
	type named struct{ Name string }
	c := newTestConfigurator()
	expectPanic(t, "a nil constructor", func() { c.RegisterTask[NoArg, NoResult](nil) })
	expectPanic(t, "a nil body", func() {
		c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] { return nil })
	})
	expectPanic(t, "a string arg", func() {
		c.RegisterTask(func(access *Access) TaskBody[named, NoResult] { return nil })
	})
	expectPanic(t, "a string result", func() {
		c.RegisterTask(func(access *Access) TaskBody[NoArg, named] { return nil })
	})
	expectPanic(t, "an uninitialized resource", func() {
		c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
			access.Read[position]()
			return nil
		})
	})
	var kept *Access
	c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		kept = access
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	c.InitResource(health{})
	expectPanic(t, "an Access kept past its constructor", func() { kept.Read[health]() })
}

type armor struct{ Value int32 }

func TestUseFoldsLocksAndCallsDirectly(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{X: 1}) // resource 0
	c.InitResource(health{Points: 10})
	c.InitResource(armor{Value: 2}) // resource 2
	damage := registerDamage(c)
	shielded := c.RegisterTask(func(access *Access) TaskBody[damageArg, health] {
		shield := access.Read[armor]()
		applyDamage := access.Use(damage)
		return func(k *Kernel, arg damageArg) health {
			return applyDamage(k, damageArg{Amount: max(arg.Amount-shield.Get().Value, 0)})
		}
	})
	if shielded.locks.reads[0] != 0b101 || shielded.locks.writes[0] != 0b010 {
		t.Fatalf("masks are reads %b writes %b, want 101 and 010", shielded.locks.reads, shielded.locks.writes)
	}
	if got := shielded.run(c.kernel, damageArg{Amount: 5}); got.Points != 6 {
		t.Fatalf("task answered %d points, want 6", got.Points)
	}
}

func TestUseWriteSupersedesUsedRead(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(health{})
	reader := c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Read[health]()
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	writer := c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Write[health]()
		access.Use(reader)
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	if writer.locks.reads[0] != 0 || writer.locks.writes[0] != 1 {
		t.Fatalf("masks are reads %b writes %b, want 0 and 1", writer.locks.reads, writer.locks.writes)
	}
}

func TestUsePinnedTaskInEitherOrder(t *testing.T) {
	c := newTestConfigurator()
	pinned := c.RegisterTask(nothing)
	c.PinToMainThread(pinned)
	user := c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Use(pinned)
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	c.PinToMainThread(user)
	used := c.RegisterTask(nothing)
	c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		access.Use(used)
		return func(k *Kernel, arg NoArg) NoResult { return NoResult{} }
	})
	c.PinToMainThread(used)
	if !used.locks.pinnedToMainThread {
		t.Fatal("pinning a used task did not pin it")
	}
}

func TestUseAnotherKernelsTaskPanics(t *testing.T) {
	c := newTestConfigurator()
	other := newTestConfigurator().RegisterTask(nothing)
	expectPanic(t, "using another kernel's task", func() {
		c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
			access.Use(other)
			return nil
		})
	})
}

func TestPinToMainThread(t *testing.T) {
	c := newTestConfigurator()
	task := c.RegisterTask(nothing)
	c.PinToMainThread(task)
	if !task.locks.pinnedToMainThread {
		t.Fatal("task is not pinned")
	}
	other := newTestConfigurator()
	expectPanic(t, "pinning another kernel's task", func() { other.PinToMainThread(task) })
	expectPanic(t, "pinning a nil task", func() { c.PinToMainThread[NoArg, NoResult](nil) })
	background := c.RegisterTask(nothing)
	c.RunInBackground(background)
	expectPanic(t, "pinning a task run in the background", func() { c.PinToMainThread(background) })
}

func TestRunInBackground(t *testing.T) {
	c := newTestConfigurator()
	task := c.RegisterTask(nothing)
	c.RunInBackground(task)
	if !task.locks.inBackground {
		t.Fatal("task is not run in the background")
	}
	other := newTestConfigurator()
	expectPanic(t, "running another kernel's task in the background", func() { other.RunInBackground(task) })
	expectPanic(t, "running a nil task in the background", func() { c.RunInBackground[NoArg, NoResult](nil) })
	pinned := c.RegisterTask(nothing)
	c.PinToMainThread(pinned)
	expectPanic(t, "running a pinned task in the background", func() { c.RunInBackground(pinned) })
}

func TestTaskRunAllocatesNothing(t *testing.T) {
	c := newTestConfigurator()
	c.InitResource(position{})
	c.InitResource(health{Points: 1 << 30})
	task := registerDamage(c)
	if got := testing.AllocsPerRun(1000, func() { task.run(c.kernel, damageArg{Amount: 1}) }); got != 0 {
		t.Fatalf("running a task allocated %v times", got)
	}
}
