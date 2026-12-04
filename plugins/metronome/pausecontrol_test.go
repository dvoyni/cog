package metronome_test

import (
	"context"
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
	plugin *metronome.Plugin
	action func(control metronome.PauseControl)
}

// spawnControlled spawns a kernel of metronome on clock pacing tracks, and a
// test plugin whose Init runs init and registers the controller's task, and
// answers the controller.
func spawnControlled(t *testing.T, clock metronome.Clock, tracks []metronome.Track, init func(c *kernel.Configurator)) *controller {
	t.Helper()
	controlled := &controller{plugin: metronome.NewPlugin()}
	controlled.kernel = spawnPlugin(t, controlled.plugin, metronomeConfig(clock, tracks...), func(c *kernel.Configurator) {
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

// stepOnce steps the tracks named once, times times, and waits until the
// steps have settled.
func (c *controller) stepOnce(t *testing.T, times int, tracks ...string) {
	t.Helper()
	c.do(func(control metronome.PauseControl) { control.StepOnce(times, tracks...) })
	c.waitSteppedOnce(t)
}

// waitSteppedOnce waits until every step once asked has settled.
func (c *controller) waitSteppedOnce(t *testing.T) {
	t.Helper()
	if err := c.plugin.WaitSteppedOnce(t.Context()); err != nil {
		t.Fatal(err)
	}
}

// paused answers whether the track named is paused.
func (c *controller) paused(track string) bool {
	var paused bool
	c.do(func(control metronome.PauseControl) { paused = control.Paused(track) })
	return paused
}

// checkStillBeating waits for both tracks to publish ten beats more, and
// fails t unless each track's beats keep TimeFromStart the sum of Delta +
// Lost and the draw track's beats show ever later ticks of the update track,
// each at an Alpha in [0,1).
func checkStillBeating(t *testing.T, update, draw *recorder) {
	t.Helper()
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
		{"StepOnce of a name of no track", func(control metronome.PauseControl) { control.StepOnce(1, "update", "missing") }, `"missing"`},
		{"StepOnce of no name", func(control metronome.PauseControl) { control.StepOnce(1) }, "no track named"},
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
	checkStillBeating(t, update, draw)
}

func TestSteppingOncePublishesTheNextBeatsAndKeepsTheTrackPaused(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update := &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
	})

	clock.Advance(250 * ms)
	// Ten steps, more than MaxDebt's 4, from the running track's own 250ms:
	// it is paused first, and drops none.
	control.stepOnce(t, 10, "update")
	if got, want := update.all(), fixedBeats(100*ms, 1, 12); !slices.Equal(got, want) {
		t.Fatalf("stepped once ten times at 250ms, the update track published %v, want %v", got, want)
	}
	if !control.paused("update") {
		t.Fatal("the update track runs after stepping once, want it paused")
	}
	clock.Advance(time.Second)
	control.stepOnce(t, 1, "update")
	if got, want := update.all(), fixedBeats(100*ms, 1, 13); !slices.Equal(got, want) {
		t.Fatalf("a second of clock later and one more step, the update track published %v, want %v", got, want)
	}

	// Its own time is 1350ms, stepped 1.1s past its pause, so resumed at the
	// clock's 1250ms its next deadline, 1400ms of its own, is 50ms away.
	control.resume("update")
	clock.Advance(49 * ms)
	if got := len(update.all()); got != 13 {
		t.Fatalf("49ms after resuming the update track had published %d beats, want 13", got)
	}
	clock.Advance(ms)
	updates := update.all()
	if want := fixedBeats(100*ms, 1, 14); !slices.Equal(updates, want) {
		t.Fatalf("50ms after resuming the update track published %v, want %v", updates, want)
	}
	checkInvariant(t, updates)
}

func TestSteppingOnceWalksTheTracksNamedDeadlineByDeadline(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update, slow, draw, sequence := &recorder{}, &recorder{}, &recorder{}, &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[slowEvent]("slow", metronome.FixedStep(4)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, slow, slowBeat)
		record(c, draw, drawBeat)
		record(c, sequence, updateBeat)
		record(c, sequence, slowBeat)
		record(c, sequence, drawBeat)
	})

	clock.Advance(200 * ms)
	control.pause("update", "slow", "draw")
	before := len(sequence.all())
	// Five of the update track's steps: 500ms of each track's own time, from
	// 200ms to 700ms.
	control.stepOnce(t, 5, "update", "slow", "draw")
	if got, want := update.all(), fixedBeats(100*ms, 1, 7); !slices.Equal(got, want) {
		t.Errorf("the update track published %v, want %v", got, want)
	}
	if got, want := slow.all(), fixedBeats(250*ms, 1, 2); !slices.Equal(got, want) {
		t.Errorf("the slow track published %v, want %v", got, want)
	}
	stepDraw := variableBeat(2, 500*ms, 0, 700*ms)
	if got, want := draw.all(), []metronome.Beat{variableBeat(1, 200*ms, 0, 200*ms), stepDraw}; !slices.Equal(got, want) {
		t.Errorf("the draw track published %v, want %v", got, want)
	}
	stepped := sequence.all()[before:]
	for i, beat := range stepped {
		if i > 0 && beat.TimeFromStart < stepped[i-1].TimeFromStart {
			t.Fatalf("stepping once ran beat %v after the later %v", beat, stepped[i-1])
		}
	}
	if last := stepped[len(stepped)-1]; last != stepDraw {
		t.Fatalf("stepping once ran %v last, want the draw track's beat %v after the fixed-step tracks'", last, stepDraw)
	}

	// Only the tracks named move: the slow track's own time goes on to 950ms.
	control.stepOnce(t, 1, "slow")
	if got, want := slow.all(), fixedBeats(250*ms, 1, 3); !slices.Equal(got, want) {
		t.Errorf("stepped once alone, the slow track published %v, want %v", got, want)
	}
	if got := len(update.all()) + len(draw.all()); got != 9 {
		t.Errorf("stepping the slow track alone moved the others: %d beats, want 9", got)
	}
	checkInvariant(t, update.all())
	checkInvariant(t, slow.all())
	checkInvariant(t, draw.all())
}

func TestSteppingAVariableTrackFirstBeatsItAtItsOwnTimeMovingNoOtherTrack(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	update, draw, other := &recorder{}, &recorder{}, &recorder{}
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
		metronome.NewTrack[otherDrawEvent]("other", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
		record(c, other, otherDrawBeat)
	})
	clock.Advance(200 * ms)
	control.pause("update", "draw", "other")
	clock.Advance(time.Second)

	control.stepOnce(t, 3, "draw")

	// Its own time stands at 200ms, where it beat last, however much clock
	// time passes: each beat stands for none of it.
	want := []metronome.Beat{variableBeat(1, 200*ms, 0, 200*ms), variableBeat(2, 0, 0, 200*ms), variableBeat(3, 0, 0, 200*ms), variableBeat(4, 0, 0, 200*ms)}
	if got := draw.all(); !slices.Equal(got, want) {
		t.Errorf("stepped once three times, the draw track published %v, want %v", got, want)
	}
	if got, want := update.all(), fixedBeats(100*ms, 1, 2); !slices.Equal(got, want) {
		t.Errorf("stepping the draw track moved the update track: %v, want %v", got, want)
	}
	if got := len(other.all()); got != 1 {
		t.Errorf("stepping the draw track alone moved the other variable track: %d beats, want 1", got)
	}
	if !control.paused("draw") {
		t.Error("the draw track runs after stepping once, want it paused")
	}

	// Each variable track named beats, and none of its beats is dropped by
	// MinInterval.
	control.stepOnce(t, 2, "other", "draw")
	if got, gotOther := len(draw.all()), len(other.all()); got != 6 || gotOther != 3 {
		t.Errorf("stepped twice together, the draw and other tracks published %d and %d beats, want 6 and 3", got, gotOther)
	}
}

func TestResumingAVariableTrackDropsTheBeatsItsStepOnceOwes(t *testing.T) {
	clock := metronome.NewManualClock()
	published := &recorder{}
	gate := make(chan struct{})
	// One beat in flight at most, each held by gate: the step's beats after
	// the first wait for it.
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {
		heldRecord(c, published, drawBeat, gate)
	})
	control.pause("draw")

	control.do(func(control metronome.PauseControl) { control.StepOnce(5, "draw") })
	control.resume("draw")
	close(gate)
	control.waitSteppedOnce(t)

	// The clock never moved: a beat at its start, if the track beat before
	// the pause, and the step's first, in flight when it was resumed.
	if got := len(published.all()); got > 2 {
		t.Errorf("resumed with its step's first beat held, the draw track published %d beats, want 2 at most", got)
	}
}

func TestTrackNameAnswersTheTrackOfAnEvent(t *testing.T) {
	control := spawnControlled(t, metronome.NewManualClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {})

	control.do(func(control metronome.PauseControl) {
		if name, ok := control.TrackName[drawEvent](); name != "draw" || !ok {
			t.Errorf("TrackName of drawEvent answered %q, %v; want draw, true", name, ok)
		}
		if name, ok := control.TrackName[otherDrawEvent](); name != "" || ok {
			t.Errorf("TrackName of an event no track publishes answered %q, %v; want \"\", false", name, ok)
		}
	})
}

func TestAStepOnceSettlesOnceItsLastBeatHasFinished(t *testing.T) {
	clock := metronome.NewManualClock()
	r := &recorder{}
	gate := make(chan struct{})
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
	}, func(c *kernel.Configurator) {
		// The job of tick 2, the step's last beat, waits for gate.
		task := c.RegisterTask(func(access *kernel.Access) kernel.TaskBody[metronome.UpdateEvent, kernel.NoResult] {
			return func(k *kernel.Kernel, event metronome.UpdateEvent) kernel.NoResult {
				if event.Tick == 2 {
					<-gate
				}
				r.add(event.Beat)
				return kernel.NoResult{}
			}
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return event, ex.Schedule(task, event, in).Handle()
		})
	})

	control.do(func(control metronome.PauseControl) { control.StepOnce(2, "update") })
	waitHeld(t, control.plugin.WaitSteppedOnce)
	if got, want := r.all(), fixedBeats(100*time.Millisecond, 1, 1); !slices.Equal(got, want) {
		t.Fatalf("with the last beat held the jobs had seen %v, want %v", got, want)
	}
	close(gate)
	control.waitSteppedOnce(t)
	if got, want := r.all(), fixedBeats(100*time.Millisecond, 1, 2); !slices.Equal(got, want) {
		t.Fatalf("once the step settled the jobs had seen %v, want %v", got, want)
	}
}

func TestResumingATrackTakesItOutOfTheStepOnce(t *testing.T) {
	const ms = time.Millisecond
	clock := metronome.NewManualClock()
	published := &recorder{}
	gate := make(chan struct{})
	control := spawnControlled(t, clock, []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
	}, func(c *kernel.Configurator) {
		heldRecord(c, published, updateBeat, gate)
	})

	control.do(func(control metronome.PauseControl) { control.StepOnce(5, "update") })
	waitPublished(t, published, 1)
	control.resume("update")
	close(gate)
	control.waitSteppedOnce(t)
	if err := clock.Wait(t.Context()); err != nil {
		t.Fatal(err)
	}
	if got, want := published.all(), fixedBeats(100*ms, 1, 1); !slices.Equal(got, want) {
		t.Fatalf("resumed while its first stepped beat was in flight, the update track published %v, want %v", got, want)
	}
	// Its own time is 100ms, as far as the step had walked, so its next
	// deadline is 100ms away.
	clock.Advance(100 * ms)
	if got, want := published.all(), fixedBeats(100*ms, 1, 2); !slices.Equal(got, want) {
		t.Fatalf("100ms after resuming the update track published %v, want %v", got, want)
	}
}

func TestMisusingStepOncePanicsSteppingNothing(t *testing.T) {
	control := spawnControlled(t, metronome.NewManualClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	}, func(c *kernel.Configurator) {})

	for _, test := range []struct {
		name    string
		times   int
		tracks  []string
		mention string
	}{
		{"a fixed-step track after a variable track first", 1, []string{"draw", "update"}, `fixed-step track "update" after the variable track "draw"`},
		{"zero times", 0, []string{"update"}, "0 times"},
		{"601 times", 601, []string{"update"}, "601 times"},
	} {
		t.Run(test.name, func(t *testing.T) {
			var recovered any
			control.do(func(control metronome.PauseControl) {
				defer func() { recovered = recover() }()
				control.StepOnce(test.times, test.tracks...)
			})
			if message := fmt.Sprint(recovered); !strings.Contains(message, test.mention) {
				t.Fatalf("it panicked with %q, want a panic naming %s", message, test.mention)
			}
			if control.paused("update") || control.paused("draw") {
				t.Fatal("a StepOnce that panicked paused a track")
			}
		})
	}
	control.stepOnce(t, 600, "update")
}

// stepEvent is what TestSteppingOnceAllocatesNothing publishes: its one
// handler schedules the job that steps the tracks once.
type stepEvent struct{}

func TestSteppingOnceAllocatesNothing(t *testing.T) {
	plugin := metronome.NewPlugin()
	k := spawnPlugin(t, plugin, metronomeConfig(metronome.NewManualClock(),
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(10)),
		metronome.NewTrack[drawEvent]("draw", metronome.Variable()),
	), func(c *kernel.Configurator) {
		step := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, control kernel.Write[metronome.PauseControl]) kernel.NoResult {
			control.Get().StepOnce(2, "update", "draw")
			return kernel.NoResult{}
		})
		c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event stepEvent) (stepEvent, kernel.JobHandle) {
			return event, ex.Schedule(step, kernel.NoArg{}, in).Handle()
		})
		discard[metronome.UpdateEvent](c)
		discard[drawEvent](c)
	})

	signal := kernel.NewSignal()
	stepOnce := func() {
		_, out := k.Publish(stepEvent{})
		k.Notify(signal, out)
		<-signal.C()
		if err := plugin.WaitSteppedOnce(context.Background()); err != nil {
			t.Fatal(err)
		}
	}
	stepOnce()
	if got := testing.AllocsPerRun(1000, stepOnce); got != 0 {
		t.Fatalf("stepping once, its beats published and settled, allocated %v times", got)
	}
}

func TestSteppingOnceWhileTracksBeat(t *testing.T) {
	update, draw := &recorder{}, &recorder{}
	drawSettings := interpolatingDraw()
	drawSettings.MinInterval = time.Millisecond / 2
	// Real time, so the tracks beat while a job steps them once, and resume
	// while the walk may still be under way.
	control := spawnControlled(t, metronome.NewWallClock(), []metronome.Track{
		metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(1000)),
		metronome.NewTrack[drawEvent]("draw", drawSettings),
	}, func(c *kernel.Configurator) {
		record(c, update, updateBeat)
		record(c, draw, drawBeat)
	})

	for i := range 100 {
		control.do(func(control metronome.PauseControl) {
			control.StepOnce(3, "update", "draw")
			if i%2 == 0 {
				control.Resume("draw")
			}
		})
		if i%3 == 0 {
			control.waitSteppedOnce(t)
		}
		control.resume("update", "draw")
		time.Sleep(100 * time.Microsecond)
	}
	control.waitSteppedOnce(t)
	checkStillBeating(t, update, draw)
}
