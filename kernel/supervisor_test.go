package kernel

import (
	"errors"
	"maps"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"
)

func TestSpawnAssignsFreshIDs(t *testing.T) {
	s := NewSupervisor(nil)
	first, err := s.Spawn(nil, 2)
	if err != nil {
		t.Fatal(err)
	}
	second, err := s.Spawn(nil, 1)
	if err != nil {
		t.Fatal(err)
	}
	if first == 0 || second <= first {
		t.Fatalf("Spawn answered %d then %d, want increasing non-zero IDs", first, second)
	}
	if k := s.GetKernel(first); k == nil || k.ID() != first {
		t.Fatalf("GetKernel(%d) answered %v", first, k)
	}
}

func TestQuitKernelRemovesKernel(t *testing.T) {
	s := NewSupervisor(nil)
	id, _ := s.Spawn(nil, 2)
	s.QuitKernel(id)
	if s.GetKernel(id) != nil {
		t.Fatal("GetKernel answered a kernel quitting")
	}
	s.QuitKernel(id) // not live: does nothing
	select {
	case <-s.Done():
		t.Fatal("quitting the last kernel closed Done")
	default:
	}
}

func TestTerminateClosesDoneOnceKernelsAreGone(t *testing.T) {
	s := NewSupervisor(nil)
	for range 3 {
		if _, err := s.Spawn(nil, 2); err != nil {
			t.Fatal(err)
		}
	}
	s.Terminate()
	s.Terminate()
	select {
	case <-s.Done():
	case <-time.After(5 * time.Second):
		t.Fatal("Done never closed")
	}
	if len(s.kernels) != 0 {
		t.Fatal("kernels left after Done")
	}
	if _, err := s.Spawn(nil, 2); !errors.Is(err, ErrTerminating) {
		t.Fatalf("Spawn after Terminate answered %v, want ErrTerminating", err)
	}
	if s.WaitMainThread() {
		t.Fatal("WaitMainThread answered true after Done")
	}
}

func TestTerminateWithNoKernelsClosesDone(t *testing.T) {
	s := NewSupervisor(nil)
	s.Terminate()
	select {
	case <-s.Done():
	case <-time.After(5 * time.Second):
		t.Fatal("Done never closed")
	}
}

func TestBroadcastFollowsSpawnAndQuitKernel(t *testing.T) {
	s := NewSupervisor(nil)
	first, _ := s.Spawn(nil, 2)
	second, _ := s.Spawn(nil, 2)
	third, _ := s.Spawn(nil, 2)
	before := s.spawnOrder
	s.QuitKernel(second)
	ids := []KernelID{}
	for _, k := range s.spawnOrder {
		ids = append(ids, k.ID())
	}
	if !slices.Equal(ids, []KernelID{first, third}) {
		t.Fatalf("spawn order after QuitKernel is %v, want [%d %d]", ids, first, third)
	}
	if len(before) != 3 || before[1].ID() != second {
		t.Fatal("QuitKernel changed a spawn order a Broadcast may still hold")
	}
	if got := testing.AllocsPerRun(100, func() { s.Broadcast(struct{ Value int32 }{1}) }); got != 0 {
		t.Fatalf("Broadcast allocated %v times", got)
	}
}

func TestPinnedJobWakesMainThread(t *testing.T) {
	s := NewSupervisor(nil)
	id, _ := s.Spawn(nil, 2)
	woke := make(chan bool)
	go func() { woke <- s.WaitMainThread() }()
	s.pushPinned(s.GetKernel(id), JobHandle{})
	select {
	case ok := <-woke:
		if !ok {
			t.Fatal("WaitMainThread answered false before Done")
		}
	case <-time.After(5 * time.Second):
		t.Fatal("WaitMainThread never woke")
	}
}

func TestWaitMainThreadWakesOnTerminate(t *testing.T) {
	s := NewSupervisor(nil)
	woke := make(chan bool)
	go func() { woke <- s.WaitMainThread() }()
	s.Terminate()
	select {
	case ok := <-woke:
		if ok {
			t.Fatal("WaitMainThread answered true on Terminate")
		}
	case <-time.After(5 * time.Second):
		t.Fatal("WaitMainThread never woke")
	}
}

func TestConcurrentSpawnQuitKernelTerminate(t *testing.T) {
	s := NewSupervisor(nil)
	var wait sync.WaitGroup
	for range 8 {
		wait.Go(func() {
			for range 50 {
				id, err := s.Spawn(nil, 2)
				if err != nil {
					return // terminating
				}
				s.Broadcast(struct{ Value int32 }{1})
				s.QuitKernel(id)
			}
		})
	}
	time.Sleep(time.Millisecond)
	s.Terminate()
	wait.Wait()
	select {
	case <-s.Done():
	case <-time.After(5 * time.Second):
		t.Fatal("Done never closed")
	}
}

// quittingPlugin answers a plugin whose job, scheduled on a tick, calls end
// with its kernel, and which closes destroyed from its Destroy.
func quittingPlugin(end func(k *Kernel), destroyed chan struct{}) hookPlugin {
	return hookPlugin{
		init: func(c *Configurator) {
			task := c.RegisterTask(func(access *Access) TaskBody[int32, NoResult] {
				return func(k *Kernel, arg int32) NoResult {
					end(k)
					return NoResult{}
				}
			})
			c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
				return e, ex.Schedule(task, e.Frame).Handle()
			})
		},
		destroy: func() { close(destroyed) },
	}
}

func TestKernelQuitFromItsOwnJobLeavesTheSupervisorAndTheOtherKernels(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	destroyed := make(chan struct{})
	quitter := spawnHooked(t, s, 2, quittingPlugin((*Kernel).Quit, destroyed))
	other := spawnHooked(t, s, 2, hookPlugin{})
	quitter.Publish(tick{Frame: 1})
	awaitClosed(t, destroyed, "the quitting kernel's destroy")
	if s.GetKernel(quitter.ID()) != nil {
		t.Fatal("GetKernel answered the kernel that quit")
	}
	if s.GetKernel(other.ID()) != other {
		t.Fatal("the other kernel quit with it")
	}
	select {
	case <-s.Done():
		t.Fatal("a kernel quitting closed Done")
	default:
	}
	if _, err := s.Spawn(nil, 2); err != nil {
		t.Fatalf("Spawn after a kernel quit answered %v", err)
	}
}

func TestKernelTerminateFromAJobEndsTheApplication(t *testing.T) {
	s := NewSupervisor(nil)
	destroyed := make(chan struct{})
	terminator := spawnHooked(t, s, 2, quittingPlugin((*Kernel).Terminate, destroyed))
	other := spawnHooked(t, s, 2, hookPlugin{})
	terminator.Publish(tick{Frame: 1})
	awaitClosed(t, s.Done(), "Done's close")
	awaitClosed(t, destroyed, "the terminating kernel's destroy")
	if s.GetKernel(terminator.ID()) != nil || s.GetKernel(other.ID()) != nil {
		t.Fatal("a kernel is left after Done")
	}
	if _, err := s.Spawn(nil, 2); !errors.Is(err, ErrTerminating) {
		t.Fatalf("Spawn after Kernel.Terminate answered %v, want ErrTerminating", err)
	}
}

func TestSpawnWithNoWorkersPanics(t *testing.T) {
	expectPanic(t, "no workers", func() { NewSupervisor(nil).Spawn(nil, 0) })
}

func TestSpawnHandsEachPluginItsPartOfConfig(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	received := map[PluginName]any{}
	receiver := func(name PluginName) hookPlugin {
		return hookPlugin{name: name, receive: func(config any) { received[name] = config }}
	}
	config := map[PluginName]any{"physics": 1, "render": "vulkan"}
	if _, err := s.Spawn(config, 2, receiver("physics"), receiver("render"), receiver("audio")); err != nil {
		t.Fatal(err)
	}
	want := map[PluginName]any{"physics": 1, "render": "vulkan", "audio": nil}
	if !maps.Equal(received, want) {
		t.Fatalf("plugins received %v, want %v", received, want)
	}
}

func TestSpawnWithTwoPluginsOfOneNamePanics(t *testing.T) {
	expectPanic(t, "two plugins of one name", func() {
		NewSupervisor(nil).Spawn(nil, 2, hookPlugin{name: "physics"}, hookPlugin{name: "physics"})
	})
}

func TestSpawnPanicsOnADependencyNotListedBeforeNamingBothPlugins(t *testing.T) {
	cases := []struct {
		what    string
		plugins []Plugin
		want    string
	}{
		{"a dependency listed later", []Plugin{
			hookPlugin{name: "render", dependencies: []PluginName{"platform"}},
			hookPlugin{name: "platform"},
		}, `"render"` + "\x00" + `"platform"` + "\x00" + "after"},
		{"a missing dependency", []Plugin{
			hookPlugin{name: "render", dependencies: []PluginName{"platform"}},
		}, `"render"` + "\x00" + `"platform"` + "\x00" + "not given"},
		{"a plugin naming itself", []Plugin{
			hookPlugin{name: "render", dependencies: []PluginName{"render"}},
		}, `"render"` + "\x00" + "itself"},
		{"a dependency named twice", []Plugin{
			hookPlugin{name: "platform"},
			hookPlugin{name: "render", dependencies: []PluginName{"platform", "platform"}},
		}, `"render"` + "\x00" + `"platform"` + "\x00" + "twice"},
	}
	for _, test := range cases {
		t.Run(test.what, func(t *testing.T) {
			expectPanicSaying(t, test.want, func() { NewSupervisor(nil).Spawn(nil, 2, test.plugins...) })
		})
	}
}

func TestSpawnPanicsOnABadDependencyBeforeAnyInit(t *testing.T) {
	var calls []string
	expectPanic(t, "a dependency listed later", func() {
		NewSupervisor(nil).Spawn(nil, 2,
			calledPlugin{name: "platform", calls: &calls},
			calledPlugin{name: "render", dependencies: []PluginName{"audio"}, calls: &calls},
			calledPlugin{name: "audio", calls: &calls},
		)
	})
	if len(calls) != 0 {
		t.Fatalf("calls are %v, want none before the panic", calls)
	}
}

func TestDependenciesLeaveThePluginOrderAsGiven(t *testing.T) {
	var calls []string
	s := NewSupervisor(nil)
	_, err := s.Spawn(nil, 2,
		calledPlugin{name: "audio", calls: &calls},
		calledPlugin{name: "platform", calls: &calls},
		calledPlugin{name: "render", dependencies: []PluginName{"platform"}, calls: &calls},
		calledPlugin{name: "game", dependencies: []PluginName{"render", "audio"}, calls: &calls},
	)
	if err != nil {
		t.Fatal(err)
	}
	s.Terminate()
	<-s.Done()
	want := []string{
		"audio.Init", "platform.Init", "render.Init", "game.Init",
		"audio.Start", "platform.Start", "render.Start", "game.Start",
		"game.Stop", "render.Stop", "platform.Stop", "audio.Stop",
		"game.Destroy", "render.Destroy", "platform.Destroy", "audio.Destroy",
	}
	if !slices.Equal(calls, want) {
		t.Fatalf("calls are %v, want %v", calls, want)
	}
}

// pinningPlugin answers a plugin named "pinner" whose Start publishes a tick
// scheduling a pinned task that records the tick's frame into order, and
// whose Destroy notes whether that job had run by then.
func pinningPlugin(order *recording, ranBeforeDestroy *bool, start func(k *Kernel)) hookPlugin {
	return hookPlugin{
		name: "pinner",
		init: func(c *Configurator) {
			record := recordTask(c, order)
			c.PinToMainThread(record)
			c.Subscribe(func(k *Kernel, ex *Executor, in JobHandle, e tick) (tick, JobHandle) {
				return e, ex.Schedule(record, e.Frame).Handle()
			})
		},
		start: func(k *Kernel) {
			k.Publish(tick{Frame: 1})
			if start != nil {
				start(k)
			}
		},
		destroy: func() { *ranBeforeDestroy = order.is(1) },
	}
}

// spawnAside runs spawn on a goroutine of its own, nothing ticking the main
// thread meanwhile, and answers its error, failing t if it takes seconds.
func spawnAside(t *testing.T, spawn func() error) error {
	t.Helper()
	var err error
	returned := make(chan struct{})
	go func() {
		err = spawn()
		close(returned)
	}()
	awaitClosed(t, returned, "Spawn's return")
	return err
}

func TestAFailedSpawnRunsThePinnedJobsOfThePluginsItStarted(t *testing.T) {
	s := NewSupervisor(nil)
	var order recording
	var ranBeforeDestroy bool
	var calls []string
	err := spawnAside(t, func() error {
		_, err := s.Spawn(nil, 2,
			pinningPlugin(&order, &ranBeforeDestroy, nil),
			calledPlugin{name: "failing", calls: &calls, failing: "Start"},
		)
		return err
	})
	if err == nil || !strings.Contains(err.Error(), `plugin "failing" failed to start`) {
		t.Fatalf("Spawn answered %v, want the failing plugin's start failure", err)
	}
	if !ranBeforeDestroy {
		t.Fatalf("ran %v before Destroy, want the pinned job the started plugin scheduled", &order)
	}
}

func TestASpawnRefusedByTerminateRunsThePinnedJobsOfItsPlugins(t *testing.T) {
	s := NewSupervisor(nil)
	var order recording
	var ranBeforeDestroy bool
	err := spawnAside(t, func() error {
		_, err := s.Spawn(nil, 2, pinningPlugin(&order, &ranBeforeDestroy, func(*Kernel) { s.Terminate() }))
		return err
	})
	if !errors.Is(err, ErrTerminating) {
		t.Fatalf("Spawn answered %v, want ErrTerminating", err)
	}
	if !ranBeforeDestroy {
		t.Fatalf("ran %v before Destroy, want the pinned job Start scheduled", &order)
	}
}

func TestAPinnedJobScheduledInSpawnRunsOnTheMainThreadOnceItReturns(t *testing.T) {
	s := NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	var order recording
	var ranBeforeDestroy bool
	spawnHooked(t, s, runtime.GOMAXPROCS(0), pinningPlugin(&order, &ranBeforeDestroy, nil))
	if !order.is() {
		t.Fatalf("ran %v before the main thread ticked, want nothing", &order)
	}
	s.TickMainThread()
	if !order.is(1) {
		t.Fatalf("ran %v on the tick, want the pinned job Start scheduled", &order)
	}
}
