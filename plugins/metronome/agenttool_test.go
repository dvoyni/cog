package metronome_test

import (
	"context"
	"errors"
	"reflect"
	"slices"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/mcp/capability"
	"github.com/dvoyni/cog/plugins/metronome"
)

// agent calls metronome_time in a kernel of metronome, through the Caller its
// test plugin made.
type agent struct {
	kernel *kernel.Kernel
	plugin *metronome.Plugin
	caller *capability.Caller
}

// spawnAgent spawns a kernel of metronome on clock pacing tracks, and a test
// plugin whose Init makes the agent's Caller and runs init, and answers the
// agent.
func spawnAgent(t *testing.T, clock metronome.Clock, tracks []metronome.Track, init func(c *kernel.Configurator)) *agent {
	t.Helper()
	a := &agent{plugin: metronome.NewPlugin()}
	a.kernel = spawnPlugin(t, a.plugin, metronomeConfig(clock, tracks...), func(c *kernel.Configurator) {
		a.caller = capability.NewCaller(c)
		init(c)
	})
	return a
}

// callTime calls metronome_time with request.
func (a *agent) callTime(request metronome.TimeRequest) (metronome.TimeResponse, error) {
	return a.caller.Call[metronome.TimeResponse](a.kernel, metronome.PluginName, "time", request)
}

// mustCallTime calls metronome_time with request, and fails t if it errs.
func (a *agent) mustCallTime(t *testing.T, request metronome.TimeRequest) metronome.TimeResponse {
	t.Helper()
	response, err := a.callTime(request)
	if err != nil {
		t.Fatalf("metronome_time %+v answered %v", request, err)
	}
	return response
}

// updateAndDraw answers the tracks the agent tests pace: update, fixed-step at
// 10 Hz, and draw, variable with a 5ms MinInterval.
func updateAndDraw() []metronome.Track {
	drawSettings := metronome.Variable()
	drawSettings.MinInterval = 5 * time.Millisecond
	return []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", drawSettings),
	}
}

// trackEntries answers the entries of update and draw, as updateAndDraw
// paces them, paused and at the ticks given.
func trackEntries(updatePaused bool, updateTick uint64, drawPaused bool, drawTick uint64) []metronome.TrackEntry {
	return []metronome.TrackEntry{
		{Name: "update", Kind: "fixedStep", Step: 0.1, Paused: updatePaused, Tick: updateTick},
		{Name: "draw", Kind: "variable", MinInterval: 0.005, Paused: drawPaused, Tick: drawTick},
	}
}

func TestTimeStatusAnswersEveryTrack(t *testing.T) {
	clock := metronome.NewManualClock()
	a := spawnAgent(t, clock, updateAndDraw(), func(c *kernel.Configurator) {
		discard[metronome.UpdateEvent](c)
		discard[drawEvent](c)
	})

	clock.Advance(300 * time.Millisecond)
	got := a.mustCallTime(t, metronome.TimeRequest{Action: "status"})
	want := metronome.TimeResponse{Tracks: trackEntries(false, 3, false, 1)}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("status after 300ms answered %+v, want %+v", got, want)
	}
}

func TestTimePausesAndResumesTheTracksNamed(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update := &recorder{}
	a := spawnAgent(t, clock, updateAndDraw(), func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		discard[drawEvent](c)
	})

	clock.Advance(200 * ms)
	for range 2 {
		got := a.mustCallTime(t, metronome.TimeRequest{Action: "pause", Tracks: []string{"update"}})
		if want := trackEntries(true, 2, false, 1); !slices.Equal(got.Tracks, want) {
			t.Fatalf("pausing update answered %+v, want %+v", got.Tracks, want)
		}
	}
	clock.Advance(300 * ms)
	if got, want := update.all(), fixedBeats(100*ms, 1, 2); !slices.Equal(got, want) {
		t.Fatalf("update, paused at 200ms, published %v by 500ms, want %v", got, want)
	}
	for range 2 {
		got := a.mustCallTime(t, metronome.TimeRequest{Action: "resume", Tracks: []string{"update"}})
		if want := trackEntries(false, 2, false, 2); !slices.Equal(got.Tracks, want) {
			t.Fatalf("resuming update answered %+v, want %+v", got.Tracks, want)
		}
	}
	clock.Advance(100 * ms)
	if got, want := update.all(), fixedBeats(100*ms, 1, 3); !slices.Equal(got, want) {
		t.Fatalf("update, resumed at 500ms, published %v by 600ms, want %v", got, want)
	}
}

func TestTimePauseAnswersOnceTheLastBeatOfTheTracksNamedHasFinished(t *testing.T) {
	clock := metronome.NewManualClock()
	started, release := make(chan struct{}), make(chan struct{})
	var finished atomic.Bool
	a := spawnAgent(t, clock, updateAndDraw(), func(c *kernel.Configurator) {
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			if event.Tick == 1 {
				close(started)
				<-release
				finished.Store(true)
			}
			return event, in
		})
		discard[drawEvent](c)
	})
	advanced := make(chan struct{})
	go func() {
		defer close(advanced)
		clock.Advance(100 * time.Millisecond)
	}()
	<-started

	answered := make(chan bool, 1)
	go func() {
		if _, err := a.callTime(metronome.TimeRequest{Action: "pause", Tracks: []string{"update"}}); err != nil {
			t.Errorf("pausing update answered %v", err)
		}
		answered <- finished.Load()
	}()
	select {
	case <-answered:
		t.Error("pausing update answered while its beat 1 still ran")
		close(release)
	case <-time.After(50 * time.Millisecond):
		close(release)
		if !<-answered {
			t.Error("pausing update answered before its beat 1 had finished")
		}
	}
	<-advanced
}

func TestTimeStepsOnceAndAnswersTheBeats(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update, draw := &recorder{}, &recorder{}
	a := spawnAgent(t, clock, updateAndDraw(), func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
	})

	clock.Advance(100 * ms)
	got := a.mustCallTime(t, metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update", "draw"}, Times: 3})
	want := metronome.TimeResponse{Tracks: trackEntries(true, 4, true, 2), Beats: 3}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("stepping update and draw once 3 times answered %+v, want %+v", got, want)
	}
	if got, want := update.all(), fixedBeats(100*ms, 1, 4); !slices.Equal(got, want) {
		t.Fatalf("once the step answered update had published %v, want %v", got, want)
	}
	if got, want := draw.all(), []metronome.Beat{variableBeat(1, 100*ms, 0, 100*ms), variableBeat(2, 300*ms, 0, 400*ms)}; !slices.Equal(got, want) {
		t.Fatalf("once the step answered draw had published %v, want %v", got, want)
	}

	got = a.mustCallTime(t, metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update"}})
	want = metronome.TimeResponse{Tracks: trackEntries(true, 5, true, 2), Beats: 1}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("stepping update once, no times given, answered %+v, want %+v", got, want)
	}
}

func TestTimeRefusesMisuseNamingTheTracks(t *testing.T) {
	clock := metronome.NewManualClock()
	a := spawnAgent(t, clock, updateAndDraw(), func(c *kernel.Configurator) {
		discard[metronome.UpdateEvent](c)
		discard[drawEvent](c)
	})
	clock.Advance(100 * time.Millisecond)

	for _, test := range []struct {
		name    string
		request metronome.TimeRequest
		// reason holds what the Unavailable names.
		reason []string
	}{
		{"an unknown action", metronome.TimeRequest{Action: "step", Tracks: []string{"update"}}, []string{`"step"`, "stepOnce"}},
		{"pausing no track", metronome.TimeRequest{Action: "pause"}, []string{`"update", "draw"`}},
		{"resuming no track", metronome.TimeRequest{Action: "resume", Tracks: []string{}}, []string{`"update", "draw"`}},
		{"stepping no track", metronome.TimeRequest{Action: "stepOnce"}, []string{`"update", "draw"`}},
		{"an unknown name", metronome.TimeRequest{Action: "pause", Tracks: []string{"update", "physics"}}, []string{`"physics"`, `"update", "draw"`}},
		{"a variable track first", metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"draw", "update"}}, []string{`"draw"`, "fixed-step", `"update", "draw"`}},
		{"more than 600 times", metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update"}, Times: 601}, []string{"601", "600"}},
		{"negative times", metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update"}, Times: -1}, []string{"-1", "600"}},
	} {
		t.Run(test.name, func(t *testing.T) {
			_, err := a.callTime(test.request)
			var unavailable capability.Unavailable
			if !errors.As(err, &unavailable) {
				t.Fatalf("metronome_time %+v answered %v, want Unavailable", test.request, err)
			}
			for _, named := range test.reason {
				if !strings.Contains(unavailable.Reason, named) {
					t.Errorf("metronome_time %+v answered %q, which does not name %s", test.request, unavailable.Reason, named)
				}
			}
			status := a.mustCallTime(t, metronome.TimeRequest{Action: "status"})
			if want := trackEntries(false, 1, false, 1); !slices.Equal(status.Tracks, want) {
				t.Fatalf("after metronome_time %+v status answered %+v, want the tracks unchanged, %+v", test.request, status.Tracks, want)
			}
		})
	}
}

func TestAStepOutlivingTheCallKeepsPublishing(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update := &recorder{}
	gate := make(chan struct{})
	var capabilities kernel.Socket[capability.Socket]
	plugin := metronome.NewPlugin()
	k := spawnPlugin(t, plugin, metronomeConfig(clock, updateAndDraw()...), func(c *kernel.Configurator) {
		// The test calls the capability itself, with a context that ends, as
		// the broker does at its timeout.
		capabilities = c.DeclareSocket[capability.Socket](true)
		heldRecord(c, update, updateBeat, gate)
		discard[drawEvent](c)
	})
	var timeCapability capability.Socket
	for _, entry := range capabilities.Entries() {
		if entry.Plugin == metronome.PluginName && entry.Value.Name() == "time" {
			timeCapability = entry.Value
		}
	}
	call := func(ctx context.Context, request metronome.TimeRequest) (metronome.TimeResponse, error) {
		response, err := timeCapability.Call(ctx, k, request)
		answer, _ := response.(metronome.TimeResponse)
		return answer, err
	}

	timedOut := capability.Unavailable{Reason: "the call timed out"}
	ctx, cancel := context.WithTimeoutCause(t.Context(), 50*ms, timedOut)
	defer cancel()
	if _, err := call(ctx, metronome.TimeRequest{Action: "stepOnce", Tracks: []string{"update"}, Times: 3}); err != timedOut {
		t.Fatalf("a step held past the call's end answered %v, want the context's cause, %v", err, timedOut)
	}
	status, err := call(t.Context(), metronome.TimeRequest{Action: "status"})
	if want := trackEntries(true, 1, false, 0); err != nil || !slices.Equal(status.Tracks, want) {
		t.Fatalf("status with the step's first beat held answered %+v and %v, want %+v", status.Tracks, err, want)
	}
	close(gate)
	if err := plugin.WaitSteppedOnce(t.Context()); err != nil {
		t.Fatal(err)
	}
	status, err = call(t.Context(), metronome.TimeRequest{Action: "status"})
	if want := trackEntries(true, 3, false, 0); err != nil || !slices.Equal(status.Tracks, want) {
		t.Fatalf("status once the step settled answered %+v and %v, want %+v", status.Tracks, err, want)
	}
	if got, want := update.all(), fixedBeats(100*ms, 1, 3); !slices.Equal(got, want) {
		t.Fatalf("the step published %v, want %v", got, want)
	}
}

func TestCallingTimeWhileTracksBeat(t *testing.T) {
	update, draw := &recorder{}, &recorder{}
	drawSettings := interpolatingDraw()
	drawSettings.MinInterval = time.Millisecond / 2
	// Real time, so the tracks beat while agents pause, resume, step once and
	// read them from goroutines of their own, as the broker's calls do.
	a := spawnAgent(t, metronome.NewWallClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(1000)),
		metronome.NewTrack[drawEvent]("draw", drawSettings),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
	})

	requests := []metronome.TimeRequest{
		{Action: "stepOnce", Tracks: []string{"update", "draw"}, Times: 3},
		{Action: "status"},
		{Action: "pause", Tracks: []string{"draw"}},
		{Action: "resume", Tracks: []string{"update", "draw"}},
	}
	var group sync.WaitGroup
	for _, request := range requests {
		group.Go(func() {
			for range 50 {
				if _, err := a.callTime(request); err != nil {
					t.Errorf("metronome_time %+v answered %v", request, err)
					return
				}
			}
		})
	}
	group.Wait()
	a.mustCallTime(t, metronome.TimeRequest{Action: "resume", Tracks: []string{"update", "draw"}})
	checkStillBeating(t, update, draw)
}
