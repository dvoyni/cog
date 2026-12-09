package metronome_test

import (
	"fmt"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// tickEvent is the event of a second fixed-step track.
type tickEvent struct {
	metronome.Beat
}

// publishAndWait publishes event on k and returns once its handlers' jobs
// have finished.
func publishAndWait[E any](k *kernel.Kernel, event E) {
	_, out := k.Publish(event)
	signal := kernel.NewSignal()
	k.Notify(signal, out)
	<-signal.C()
}

// suspend publishes platform's ApplicationSuspendedEvent, as platform's pump
// does when the application goes to the background, and waits for metronome
// to follow it.
func suspend(k *kernel.Kernel) { publishAndWait(k, platform.ApplicationSuspendedEvent{}) }

// comeBack publishes platform's ApplicationResumedEvent, and waits for
// metronome to follow it.
func comeBack(k *kernel.Kernel) { publishAndWait(k, platform.ApplicationResumedEvent{}) }

func TestTheSuspendPausesEveryTrackAndTheResumeCatchesNothingUp(t *testing.T) {
	clock := metronome.NewManualClock()
	updates := &recorder{}
	draws := &recorder{}
	controlled := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("render", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		record(c, updates, updateBeat)
		record(c, draws, drawBeat)
	})

	clock.Advance(200 * time.Millisecond)
	suspend(controlled.kernel)
	clock.Advance(time.Second)
	if got, want := updates.all(), fixedBeats(100*time.Millisecond, 1, 2); !slices.Equal(got, want) {
		t.Fatalf("suspended, the update track published %v, want %v", got, want)
	}
	if got := len(draws.all()); got != 1 {
		t.Fatalf("suspended, the render track beat %d times, want the 1 before the suspend", got)
	}
	controlled.do(func(control metronome.PauseControl) {
		if control.Paused("update") {
			t.Error("Paused answered true for a track only the suspend holds")
		}
	})

	comeBack(controlled.kernel)
	clock.Advance(100 * time.Millisecond)
	if got, want := updates.all(), fixedBeats(100*time.Millisecond, 1, 3); !slices.Equal(got, want) {
		t.Fatalf("once back, the update track published %v, want %v, the time away left out", got, want)
	}
	if got := draws.all(); len(got) != 2 || got[1].TimeFromStart != 300*time.Millisecond || got[1].Delta != 100*time.Millisecond {
		t.Fatalf("once back, the render track beat %v, want a second beat at 300ms standing for 100ms", got)
	}
}

func TestATrackRunningWhileSuspendedKeepsBeating(t *testing.T) {
	clock := metronome.NewManualClock()
	updates := &recorder{}
	settings := metronome.FixedStep(10)
	settings.RunWhileSuspended = true
	k := spawn(t, clock, []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", settings)}, func(c *kernel.Configurator) {
		record(c, updates, updateBeat)
	})

	suspend(k)
	clock.Advance(300 * time.Millisecond)
	if got, want := updates.all(), fixedBeats(100*time.Millisecond, 1, 3); !slices.Equal(got, want) {
		t.Fatalf("suspended, a track running while suspended published %v, want %v", got, want)
	}
}

func TestTheGamesPauseIsKeptApartFromTheSuspend(t *testing.T) {
	tracks := []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[tickEvent]("tick", metronome.FixedStep(10)),
	}
	for _, test := range []struct {
		name string
		// before acts before the suspend, and during while the application
		// is suspended.
		before, during func(control metronome.PauseControl)
		// wantUpdates is how many beats the update track publishes in all,
		// two before the suspend and one after.
		wantUpdates int
	}{
		{"paused before the suspend stays paused", func(control metronome.PauseControl) { control.Pause("update") }, nil, 0},
		{"paused while suspended stays paused", nil, func(control metronome.PauseControl) { control.Pause("update") }, 2},
		{"resumed while suspended beats again", func(control metronome.PauseControl) { control.Pause("update") }, func(control metronome.PauseControl) { control.Resume("update") }, 1},
	} {
		t.Run(test.name, func(t *testing.T) {
			clock := metronome.NewManualClock()
			updates := &recorder{}
			ticks := &recorder{}
			controlled := spawnControlled(t, clock, tracks, func(c *kernel.Configurator) {
				record(c, updates, updateBeat)
				record(c, ticks, func(event tickEvent) metronome.Beat { return event.Beat })
			})
			if test.before != nil {
				controlled.do(test.before)
			}
			clock.Advance(200 * time.Millisecond)
			suspend(controlled.kernel)
			if test.during != nil {
				controlled.do(test.during)
			}
			clock.Advance(time.Second)
			if got := len(ticks.all()); got != 2 {
				t.Fatalf("suspended, the tick track beat %d times, want the 2 before the suspend", got)
			}
			comeBack(controlled.kernel)
			clock.Advance(100 * time.Millisecond)
			if got := len(updates.all()); got != test.wantUpdates {
				t.Fatalf("the update track beat %d times, want %d", got, test.wantUpdates)
			}
			if got := len(ticks.all()); got != 3 {
				t.Fatalf("once back, the tick track beat %d times, want 3", got)
			}
		})
	}
}

func TestTheStatusTellsTheSuspendApartFromThePause(t *testing.T) {
	a := spawnAgent(t, metronome.NewManualClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[tickEvent]("tick", metronome.FixedStep(10)),
	}, func(c *kernel.Configurator) {
		discard[metronome.UpdateEvent](c)
		discard[tickEvent](c)
	})
	a.mustCallTime(t, metronome.TimeRequest{Action: "pause", Tracks: []string{"tick"}})
	suspend(a.kernel)

	response := a.mustCallTime(t, metronome.TimeRequest{Action: "status"})
	want := []metronome.TrackEntry{
		{Name: "update", Kind: "fixedStep", Step: 0.1, Suspended: true},
		{Name: "tick", Kind: "fixedStep", Step: 0.1, Paused: true},
	}
	if !slices.Equal(response.Tracks, want) {
		t.Fatalf("suspended, status answered %+v, want %+v", response.Tracks, want)
	}
}

// fakeWindows is a platform.WindowsSocket with no window, whose Pump reports
// the changes the test queued.
type fakeWindows struct {
	mutex     sync.Mutex
	queued    []platform.WindowChange
	pumpCount int
}

func (*fakeWindows) Name() kernel.PluginName { return "fakewindows" }

func (*fakeWindows) Dependencies() []kernel.PluginName { return nil }

func (f *fakeWindows) Init(c *kernel.Configurator, config any) error {
	c.BindSocket(kernel.Fill[platform.WindowsSocket](f))
	return nil
}

func (*fakeWindows) Start(*kernel.Kernel) error { return nil }

func (*fakeWindows) Stop(*kernel.Kernel) error { return nil }

func (*fakeWindows) Destroy() error { return nil }

func (*fakeWindows) Open(platform.Window, platform.WindowEntry) error { return nil }

func (*fakeWindows) Change(platform.Window, platform.WindowEntry, platform.WindowEntry) error {
	return nil
}

func (*fakeWindows) SetCursor(platform.Window, platform.CursorRequest) error { return nil }

func (*fakeWindows) EffectiveCursorMode(platform.Window) platform.CursorMode {
	return platform.CursorModeNormal
}

func (*fakeWindows) MonitorMetrics(platform.Window) (platform.MonitorMetrics, bool) {
	return platform.MonitorMetrics{}, false
}

func (*fakeWindows) SetCursorPosition(platform.Window, platform.Point) error { return nil }

func (*fakeWindows) Close(platform.Window) error { return nil }

func (*fakeWindows) ReleaseNativeHandle(platform.Window) {}

func (f *fakeWindows) Pump(changes []platform.WindowChange) []platform.WindowChange {
	f.mutex.Lock()
	defer f.mutex.Unlock()
	f.pumpCount++
	changes = append(changes, f.queued...)
	f.queued = f.queued[:0]
	return changes
}

// queue makes the next Pump report change.
func (f *fakeWindows) queue(change platform.WindowChangeKind) {
	f.mutex.Lock()
	defer f.mutex.Unlock()
	f.queued = append(f.queued, platform.WindowChange{Kind: change})
}

// countPumps answers how many times Pump has run.
func (f *fakeWindows) countPumps() int {
	f.mutex.Lock()
	defer f.mutex.Unlock()
	return f.pumpCount
}

func TestTheResumeIsPumpedWhileTheTrackPumpingIsSuspended(t *testing.T) {
	clock := metronome.NewManualClock()
	windows := &fakeWindows{}
	updates := &recorder{}
	followed := make(chan string, 2)
	game := testPlugin{init: func(c *kernel.Configurator) {
		platformTasks, _ := c.Resource[platform.Tasks]()
		processEvents := platformTasks.ProcessEvents
		task := c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[metronome.UpdateEvent, kernel.NoResult] {
			return func(k *kernel.Kernel, event metronome.UpdateEvent) kernel.NoResult {
				updates.add(event.Beat)
				return kernel.NoResult{}
			}
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			pump := ex.Schedule(processEvents, kernel.NoArg{}, in)
			return event, ex.Schedule(task, event, pump.Handle()).Handle()
		})
		// The test's handlers run after metronome's, given after it, so
		// each tells once metronome's job has followed the event.
		followedTask := c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[bool, kernel.NoResult] {
			return func(k *kernel.Kernel, suspended bool) kernel.NoResult {
				followed <- fmt.Sprint("suspended ", suspended)
				return kernel.NoResult{}
			}
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.ApplicationSuspendedEvent) (platform.ApplicationSuspendedEvent, kernel.JobHandle) {
			return event, ex.Schedule(followedTask, true, in).Handle()
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.ApplicationResumedEvent) (platform.ApplicationResumedEvent, kernel.JobHandle) {
			return event, ex.Schedule(followedTask, false, in).Handle()
		})
	}}
	s := kernel.NewSupervisor(nil)
	configs := map[kernel.PluginName]any{metronome.PluginName: &metronome.Config{
		Clock:                 clock,
		Tracks:                []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10))},
		SuspendedPumpInterval: 50 * time.Millisecond,
	}}
	if _, err := s.Spawn(configs, 2, windows, platform.NewPlugin(), metronome.NewPlugin(), game); err != nil {
		t.Fatal(err)
	}
	mainThreadDone := make(chan struct{})
	go func() {
		defer close(mainThreadDone)
		for s.WaitMainThread() {
			s.TickMainThread()
		}
	}()
	t.Cleanup(func() {
		s.Terminate()
		<-mainThreadDone
	})
	wantFollowed := func(want string) {
		t.Helper()
		select {
		case got := <-followed:
			if got != want {
				t.Fatalf("metronome followed %q, want %q", got, want)
			}
		case <-time.After(10 * time.Second):
			t.Fatalf("metronome never followed %q", want)
		}
	}

	windows.queue(platform.WindowChangeApplicationSuspended)
	clock.Advance(100 * time.Millisecond)
	wantFollowed("suspended true")
	pumpsBefore := windows.countPumps()
	clock.Advance(time.Second)
	if got := windows.countPumps() - pumpsBefore; got != 20 {
		t.Fatalf("over a second suspended, the pump ran %d times, want 20, every 50ms", got)
	}
	if got := len(updates.all()); got != 1 {
		t.Fatalf("suspended, the update track beat %d times, want the 1 before the suspend", got)
	}

	windows.queue(platform.WindowChangeApplicationResumed)
	clock.Advance(50 * time.Millisecond)
	wantFollowed("suspended false")
	pumpsBefore = windows.countPumps()
	clock.Advance(time.Second)
	if got, want := updates.all(), fixedBeats(100*time.Millisecond, 1, 11); !slices.Equal(got, want) {
		t.Fatalf("once back, the update track published %v, want %v", got, want)
	}
	if got := windows.countPumps() - pumpsBefore; got != 10 {
		t.Fatalf("over a second back, the pump ran %d times, want 10, on the update beats alone", got)
	}
}

func TestPlatformListedAfterMetronomePanics(t *testing.T) {
	defer func() {
		if message := fmt.Sprint(recover()); !strings.Contains(message, "platform is listed after metronome") {
			t.Fatalf("platform listed after metronome panicked with %q", message)
		}
	}()
	s := kernel.NewSupervisor(nil)
	t.Cleanup(s.Terminate)
	_, _ = s.Spawn(nil, 2, metronome.NewPlugin(), platform.NewPlugin())
}

// The application is suspended and comes back again and again while the
// suspended pump's own timer fires on a wall clock every millisecond, so the
// pump reads the suspend with nothing but the plugin's mutex ordering it
// after the jobs that change it. Run under -race, it fails with the pump
// reading the suspend outside the mutex.
func TestTheSuspendChangesWhileThePumpRuns(t *testing.T) {
	windows := &fakeWindows{}
	s := kernel.NewSupervisor(nil)
	configs := map[kernel.PluginName]any{metronome.PluginName: &metronome.Config{
		Tracks:                []metronome.Track{metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(1000))},
		SuspendedPumpInterval: time.Millisecond,
	}}
	id, err := s.Spawn(configs, 2, windows, platform.NewPlugin(), metronome.NewPlugin(), testPlugin{init: func(c *kernel.Configurator) {
		discard[metronome.UpdateEvent](c)
	}})
	if err != nil {
		t.Fatal(err)
	}
	mainThreadDone := make(chan struct{})
	go func() {
		defer close(mainThreadDone)
		for s.WaitMainThread() {
			s.TickMainThread()
		}
	}()
	t.Cleanup(func() {
		s.Terminate()
		<-mainThreadDone
	})
	k := s.GetKernel(id)

	for range 50 {
		suspend(k)
		time.Sleep(2 * time.Millisecond)
		comeBack(k)
	}
	if windows.countPumps() == 0 {
		t.Fatal("the pump never ran while the application was suspended")
	}
}
