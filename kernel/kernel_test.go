package kernel

import (
	"errors"
	"fmt"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"
)

// hookPlugin is a Plugin naming dependencies and running whichever of its
// hooks are set.
type hookPlugin struct {
	name         PluginName
	dependencies []PluginName
	init         func(c *Configurator)
	receive      func(config any)
	start        func(k *Kernel)
	stop         func(k *Kernel)
	destroy      func()
}

func (p hookPlugin) Name() PluginName { return p.name }

func (p hookPlugin) Dependencies() []PluginName { return p.dependencies }

func (p hookPlugin) Init(c *Configurator, config any) error {
	if p.receive != nil {
		p.receive(config)
	}
	if p.init != nil {
		p.init(c)
	}
	return nil
}

func (p hookPlugin) Start(kernel *Kernel) error {
	if p.start != nil {
		p.start(kernel)
	}
	return nil
}

func (p hookPlugin) Stop(kernel *Kernel) error {
	if p.stop != nil {
		p.stop(kernel)
	}
	return nil
}

func (p hookPlugin) Destroy() error {
	if p.destroy != nil {
		p.destroy()
	}
	return nil
}

// newPartialKernel answers a kernel holding only what its job graph and lock
// combiner need: the task table tasks, its lock table taskLocks, and a
// lockState over resources resources. Jobs they make ready wait in its ready
// queue, and nothing runs them.
func newPartialKernel(tasks []runnable, taskLocks []*taskLocks, resources int) *Kernel {
	k := &Kernel{tasks: tasks, taskLocks: taskLocks}
	k.graph.kernel = k
	k.combiner.kernel = k
	k.runner.kernel = k
	k.lifecycle.kernel = k
	k.combiner.locks = makeLockState(resources)
	return k
}

// spawnTestKernel spawns a kernel whose one plugin registers with register,
// and answers the kernel and the Configurator register was given. The
// kernel is destroyed as the test ends.
func spawnTestKernel(t testing.TB, register func(c *Configurator)) (*Kernel, *Configurator) {
	var configurator *Configurator
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	id, err := s.Spawn(nil, runtime.GOMAXPROCS(0), hookPlugin{init: func(c *Configurator) {
		configurator = c
		register(c)
	}})
	if err != nil {
		t.Fatal(err)
	}
	return s.GetKernel(id), configurator
}

// waitFor blocks until job has finished, failing t if it takes seconds.
func waitFor(t *testing.T, k *Kernel, job JobHandle) {
	t.Helper()
	sig := NewSignal()
	k.Notify(sig, job)
	select {
	case <-sig.C():
	case <-time.After(5 * time.Second):
		t.Fatal("the job never finished")
	}
}

// recording is the order jobs ran in, appended to from any worker.
type recording struct {
	mutex   sync.Mutex
	entries []int32
}

func (r *recording) record(entry int32) {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	r.entries = append(r.entries, entry)
}

func (r *recording) is(want ...int32) bool {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	return slices.Equal(r.entries, want)
}

func (r *recording) String() string {
	r.mutex.Lock()
	defer r.mutex.Unlock()
	return fmt.Sprint(r.entries)
}

// recordTask registers a task locking nothing that records its arg into r.
func recordTask(c *Configurator, r *recording) *Task[int32, NoResult] {
	return c.RegisterTask(func(access *Access) TaskBody[int32, NoResult] {
		return func(k *Kernel, arg int32) NoResult {
			r.record(arg)
			return NoResult{}
		}
	})
}

func TestPanickingJobIsLoggedAndStillFinishes(t *testing.T) {
	handler := &errorLogHandler{}
	s := NewSupervisor(handler)
	t.Cleanup(s.Terminate)
	var order recording
	var out JobHandle
	id, err := s.Spawn(nil, runtime.GOMAXPROCS(0), hookPlugin{init: func(c *Configurator) {
		panicking := c.RegisterTask(func(access *Access) TaskBody[NoArg, int32] {
			return func(k *Kernel, arg NoArg) int32 { panic("body failed") }
		})
		record := recordTask(c, &order)
		c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
			out = ex.ScheduleAfter(record, ex.Schedule(panicking, NoArg{})).Handle()
			return e, out
		})
	}})
	if err != nil {
		t.Fatal(err)
	}
	k := s.GetKernel(id)
	k.Publish(tick{})
	waitFor(t, k, out)
	if !order.is(0) {
		t.Fatalf("recorded %v, want the zero result fed on", &order)
	}
	logged := handler.logged()
	if len(logged) != 1 || !errors.Is(logged[0], ErrTaskPanicked) {
		t.Fatalf("logged %v, want one panic, ErrTaskPanicked", logged)
	}
	if !strings.Contains(logged[0].Error(), "goroutine ") {
		t.Errorf("logged %q, want the stack the body panicked on", logged[0])
	}
}

// spawnHooked spawns a kernel of plugin on s with workerCount workers,
// failing t if it cannot.
func spawnHooked(t *testing.T, s *Supervisor, workerCount int, plugin hookPlugin) *Kernel {
	t.Helper()
	id, err := s.Spawn(nil, workerCount, plugin)
	if err != nil {
		t.Fatal(err)
	}
	return s.GetKernel(id)
}

// awaitClosed blocks until done is closed, failing t if it takes seconds.
func awaitClosed(t *testing.T, done <-chan struct{}, what string) {
	t.Helper()
	select {
	case <-done:
	case <-time.After(5 * time.Second):
		t.Fatalf("%s never happened", what)
	}
}

func TestDestroyWaitsForTheJobsStopSchedules(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var order recording
	var ranBeforeDestroy bool
	destroyed := make(chan struct{})
	k := spawnHooked(t, s, runtime.GOMAXPROCS(0), hookPlugin{
		init: func(c *Configurator) {
			// Pinned, so no worker can run it: only drain keeps Destroy
			// waiting until the main thread has.
			record := recordTask(c, &order)
			c.PinToMainThread(record)
			c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
				return e, ex.Schedule(record, e.Frame).Handle()
			})
		},
		stop: func(k *Kernel) { k.Publish(tick{Frame: 1}) },
		destroy: func() {
			ranBeforeDestroy = order.is(1)
			close(destroyed)
		},
	})
	s.QuitKernel(k.ID())
	select {
	case <-destroyed:
		t.Fatal("Destroy ran before the pinned job Stop scheduled")
	case <-time.After(50 * time.Millisecond):
	}
	s.TickMainThread()
	awaitClosed(t, destroyed, "the destroy")
	if !ranBeforeDestroy {
		t.Fatalf("ran %v before Destroy, want the job Stop scheduled", &order)
	}
}

func TestPublishAfterQuitPublishesNothing(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var handled bool
	destroyed := make(chan struct{})
	k := spawnHooked(t, s, runtime.GOMAXPROCS(0), hookPlugin{
		init: func(c *Configurator) {
			c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
				handled = true
				return e, ex.Join()
			})
		},
		destroy: func() { close(destroyed) },
	})
	s.QuitKernel(k.ID())
	awaitClosed(t, destroyed, "the destroy")
	if event, out := k.Publish(tick{Frame: 4}); handled || event.Frame != 4 || out != (JobHandle{}) {
		t.Fatalf("Publish after quit answered %v, %v, handled %v", event, out, handled)
	}
}

func TestPinnedJobRunsOnTickMainThread(t *testing.T) {
	var order recording
	var out JobHandle
	k, _ := spawnTestKernel(t, func(c *Configurator) {
		record := recordTask(c, &order)
		c.PinToMainThread(record)
		c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
			out = ex.Schedule(record, 7).Handle()
			return e, out
		})
	})
	k.Publish(tick{})
	if order.is(7) {
		t.Fatal("the pinned job ran before the main thread ticked")
	}
	k.supervisor.TickMainThread()
	if !order.is(7) {
		t.Fatalf("ran %v, want the pinned job on the tick", &order)
	}
	waitFor(t, k, out)
}

// On one worker, held by a job until the whole batch is ready, a job made
// ready after three background jobs runs before them, and they run after it
// in the order they became ready.
func TestABackgroundJobWaitsUntilNoOtherJobIsReady(t *testing.T) {
	var order recording
	var out JobHandle
	gate := make(chan struct{})
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	k := spawnHooked(t, s, 1, hookPlugin{init: func(c *Configurator) {
		hold := holdTask(c, gate)
		record := recordTask(c, &order)
		background := recordTask(c, &order)
		c.RunInBackground(background)
		c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
			out = ex.Schedule(hold, NoArg{}).Handle()
			for entry := range int32(3) {
				out = ex.Join(out, ex.Schedule(background, entry+1).Handle())
			}
			out = ex.Join(out, ex.Schedule(record, 4).Handle())
			return e, out
		})
	}})
	k.Publish(tick{})
	close(gate)
	waitFor(t, k, out)
	if !order.is(4, 1, 2, 3) {
		t.Fatalf("ran %v, want 4 before the background jobs 1, 2 and 3", &order)
	}
}

// On one worker, held by a job until the whole batch is ready, a background
// job writing a resource holds no lock while it waits: a job writing it,
// made ready after it, runs first.
func TestABackgroundJobHoldsNoLockWhileItWaits(t *testing.T) {
	var order recording
	var out JobHandle
	gate := make(chan struct{})
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	k := spawnHooked(t, s, 1, hookPlugin{init: func(c *Configurator) {
		c.InitResource(total{})
		hold := holdTask(c, gate)
		writeTotal := func(access *Access) TaskBody[int32, NoResult] {
			access.Write[total]()
			return func(k *Kernel, arg int32) NoResult {
				order.record(arg)
				return NoResult{}
			}
		}
		background := c.RegisterTask(writeTotal)
		c.RunInBackground(background)
		record := c.RegisterTask(writeTotal)
		c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
			held := ex.Schedule(hold, NoArg{}).Handle()
			out = ex.Join(held, ex.Schedule(background, 1).Handle(), ex.Schedule(record, 2).Handle())
			return e, out
		})
	}})
	k.Publish(tick{})
	close(gate)
	waitFor(t, k, out)
	if !order.is(2, 1) {
		t.Fatalf("ran %v, want 2 before the background job 1 writing the same resource", &order)
	}
}

// holdTask registers a task locking nothing whose jobs wait until gate is
// closed.
func holdTask(c *Configurator, gate chan struct{}) *Task[NoArg, NoResult] {
	return c.RegisterTask(func(access *Access) TaskBody[NoArg, NoResult] {
		return func(k *Kernel, arg NoArg) NoResult {
			<-gate
			return NoResult{}
		}
	})
}
