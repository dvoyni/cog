package metronome_test

import (
	"fmt"
	"math"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
)

// controlEvent is what controller.do publishes: its one handler schedules the
// job that runs the test's action.
type controlEvent struct{}

// controller runs a test's actions on PauseControl from a job holding its
// write lock, as a game's task would.
type controller struct {
	kernel *kernel.Kernel
	action func(control metronome.PauseControl)
}

// spawnControlled spawns a kernel of metronome on clock pacing tracks, and a
// test plugin whose Init runs init and registers the controller's task, and
// answers the controller.
func spawnControlled(t *testing.T, clock metronome.Clock, tracks []metronome.Track, init func(c *kernel.Configurator)) *controller {
	t.Helper()
	controlled := &controller{}
	controlled.kernel = spawn(t, clock, tracks, func(c *kernel.Configurator) {
		task := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, control kernel.Write[metronome.PauseControl]) kernel.NoResult {
			controlled.action(control.Get())
			return kernel.NoResult{}
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event controlEvent) (controlEvent, kernel.JobHandle) {
			return event, ex.Schedule(task, kernel.NoArg{}, in).Handle()
		})
		init(c)
	})
	return controlled
}

// do runs action on PauseControl from a job, and returns once the job has
// finished.
func (c *controller) do(action func(control metronome.PauseControl)) {
	c.action = action
	_, out := c.kernel.Publish(controlEvent{})
	signal := kernel.NewSignal()
	c.kernel.Notify(signal, out)
	<-signal.C()
}

// pause pauses the tracks named.
func (c *controller) pause(tracks ...string) {
	c.do(func(control metronome.PauseControl) { control.Pause(tracks...) })
}

// resume resumes the tracks named.
func (c *controller) resume(tracks ...string) {
	c.do(func(control metronome.PauseControl) { control.Resume(tracks...) })
}

func TestAPausedTrackPublishesNothingWhileTheOthersGoOn(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update, slow, draw := &recorder{}, &recorder{}, &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[slowEvent]("slow", metronome.FixedStep(4)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, slow, slowBeat)
		record(c, draw, drawBeat)
	})

	clock.Advance(200 * ms)
	control.pause("update", "draw")
	clock.Advance(800 * ms)
	if got, want := update.all(), fixedBeats(100*ms, 1, 2); !slices.Equal(got, want) {
		t.Errorf("the update track, paused at 200ms, published %v by 1s, want %v", got, want)
	}
	if got, want := draw.all(), []metronome.Beat{variableBeat(1, 200*ms, 0, 200*ms)}; !slices.Equal(got, want) {
		t.Errorf("the draw track, paused at 200ms, published %v by 1s, want %v", got, want)
	}
	if got, want := slow.all(), fixedBeats(250*ms, 1, 4); !slices.Equal(got, want) {
		t.Errorf("the slow track, never paused, published %v by 1s, want %v", got, want)
	}
	for track, want := range map[string]bool{"update": true, "draw": true, "slow": false} {
		var got bool
		control.do(func(control metronome.PauseControl) { got = control.Paused(track) })
		if got != want {
			t.Errorf("Paused(%q) answered %v, want %v", track, got, want)
		}
	}
}

func TestAResumedTrackOwesNothingForTheTimeItWasPaused(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update, draw := &recorder{}, &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
	})

	clock.Advance(250 * ms)
	control.pause("update", "draw")
	clock.Advance(500 * ms)
	// Pausing a paused track changes nothing: the pause still dates from
	// 250ms.
	control.pause("update")
	clock.Jump(time.Second)
	if err := clock.Wait(t.Context()); err != nil {
		t.Fatal(err)
	}
	control.resume("update", "draw")
	control.resume("update")
	if err := clock.Wait(t.Context()); err != nil {
		t.Fatal(err)
	}
	if got, want := update.all(), fixedBeats(100*ms, 1, 2); !slices.Equal(got, want) {
		t.Fatalf("resumed after 1.5s paused, the update track published %v, want nothing owed after %v", got, want)
	}

	clock.Advance(350 * ms)
	updates := update.all()
	if want := fixedBeats(100*ms, 1, 6); !slices.Equal(updates, want) {
		t.Errorf("350ms after resuming the update track published %v, want %v", updates, want)
	}
	draws := draw.all()
	if want := []metronome.Beat{variableBeat(1, 250*ms, 0, 250*ms), variableBeat(2, 350*ms, 0, 600*ms)}; !slices.Equal(draws, want) {
		t.Errorf("350ms after resuming the draw track published %v, want %v", draws, want)
	}
	checkInvariant(t, updates)
	checkInvariant(t, draws)
}

func TestInterpolatingAgainstAPausedReferenceShowsItsLastTick(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	r := &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", interpolatingDraw()),
	}, func(c *kernel.Configurator) {
		record(c, r, drawBeat)
	})

	clock.Advance(150 * ms)
	control.pause("update")
	clock.Advance(300 * ms)
	clock.Advance(100 * ms)
	control.resume("update")
	clock.Advance(75 * ms)
	// Draw beats at 150, 450 and 550ms against the update track paused from
	// 150 to 550ms, then at 625ms: the update track's own time is 225ms, past
	// tick 2, due at 200ms of it.
	want := []interpolation{{1, 0.5}, {1, math.Nextafter32(1, 0)}, {1, math.Nextafter32(1, 0)}, {2, 0.25}}
	if got := interpolations(r.all()); !slices.Equal(got, want) {
		t.Fatalf("the draw track interpolated %v, want %v", got, want)
	}
}

func TestMisusingPauseControlPanicsNamingTheMistake(t *testing.T) {
	control := spawnControlled(t, metronome.NewManualClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {})

	for _, test := range []struct {
		name    string
		action  func(control metronome.PauseControl)
		mention string
	}{
		{"Pause of a name of no track", func(control metronome.PauseControl) { control.Pause("update", "missing") }, `"missing"`},
		{"Resume of a name of no track", func(control metronome.PauseControl) { control.Resume("draw", "missing") }, `"missing"`},
		{"Paused of a name of no track", func(control metronome.PauseControl) { control.Paused("missing") }, `"missing"`},
		{"Pause of no name", func(control metronome.PauseControl) { control.Pause() }, "no track named"},
		{"Resume of no name", func(control metronome.PauseControl) { control.Resume() }, "no track named"},
	} {
		t.Run(test.name, func(t *testing.T) {
			var recovered any
			control.do(func(control metronome.PauseControl) {
				defer func() { recovered = recover() }()
				test.action(control)
			})
			message := fmt.Sprint(recovered)
			if !strings.Contains(message, test.mention) || !strings.Contains(message, `"update", "draw"`) {
				t.Fatalf("it panicked with %q, want a panic naming %s and the tracks there are", message, test.mention)
			}
		})
	}
	var paused bool
	control.do(func(control metronome.PauseControl) { paused = control.Paused("update") })
	if paused {
		t.Fatal("a Pause panicking on a name of no track paused the track named before it")
	}
}

func TestPausingAndResumingAllocateNothing(t *testing.T) {
	control := spawnControlled(t, metronome.NewManualClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {})

	var allocations float64
	control.do(func(control metronome.PauseControl) {
		allocations = testing.AllocsPerRun(1000, func() {
			control.Pause("update", "draw")
			control.Paused("update")
			control.Resume("update", "draw")
		})
	})
	if allocations != 0 {
		t.Fatalf("pausing and resuming allocated %v times", allocations)
	}
}

func TestPausingAndResumingWhileTracksBeat(t *testing.T) {
	update, draw := &recorder{}, &recorder{}
	drawSettings := interpolatingDraw()
	drawSettings.MinInterval = time.Millisecond / 2
	// Real time, so the tracks beat while a job pauses and resumes them, the
	// track goroutines reading the pause state as it changes.
	control := spawnControlled(t, metronome.NewWallClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(1000)),
		metronome.NewTrack[drawEvent]("draw", drawSettings),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
	})

	control.do(func(control metronome.PauseControl) {
		for i := range 200 {
			if i%3 == 0 {
				control.Pause("update")
			} else {
				control.Pause("update", "draw")
			}
			time.Sleep(50 * time.Microsecond)
			control.Resume("update", "draw")
			time.Sleep(50 * time.Microsecond)
		}
	})
	waitPublished(t, update, len(update.all())+10)
	waitPublished(t, draw, len(draw.all())+10)
	checkInvariant(t, update.all())
	draws := draw.all()
	checkInvariant(t, draws)
	for i, beat := range draws {
		if i > 0 && beat.InterpolatedTick < draws[i-1].InterpolatedTick {
			t.Fatalf("draw beat %v shows an earlier tick than the beat before it, %v", beat, draws[i-1])
		}
		if beat.Alpha < 0 || beat.Alpha >= 1 {
			t.Fatalf("draw beat %v has an Alpha outside [0,1)", beat)
		}
	}
}
