package ui_test

import (
	"math"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
)

// journal notes what jobs did, in the order they did it.
type journal struct {
	mutex sync.Mutex
	notes []string
}

// note appends note.
func (j *journal) note(note string) {
	j.mutex.Lock()
	defer j.mutex.Unlock()
	j.notes = append(j.notes, note)
}

// takeNotes answers what was noted, and forgets it.
func (j *journal) takeNotes() []string {
	j.mutex.Lock()
	defer j.mutex.Unlock()
	notes := j.notes
	j.notes = nil
	return notes
}

func TestAnUpdateReactsThenDeclaresThenLaysOutWhatReactingChanged(t *testing.T) {
	var log journal
	// width is the game's state, which reacting changes and declaring shows.
	width := float32(10)
	plugin := testPlugin{name: "game", init: func(configurator *kernel.Configurator) {
		react := configurator.RegisterTask0(func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
			time.Sleep(20 * time.Millisecond)
			width += 5
			log.note("reacted")
			return kernel.NoResult{}
		})
		declare := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, tree tree) kernel.NoResult {
			log.note("declared")
			tree.Add(0, tree.NewElement().ID(1).Width(width).Height(10))
			return kernel.NoResult{}
		})
		joinReacting(configurator, react, kernel.NoArg{})
		joinDeclaring(configurator, declare, kernel.NoArg{})
	}}
	h := newHarness(t, plugin)

	h.Step()

	if notes := log.takeNotes(); !slices.Equal(notes, []string{"reacted", "declared"}) {
		t.Errorf("the update ran %v, want reacting to end before declaring starts", notes)
	}
	expectRect(t, h, 1, m.Rect{Width: 15, Height: 10})
}

func TestTheEventsCarryTheUpdatesBeat(t *testing.T) {
	var log journal
	noteBeat := func(event string, beat metronome.Beat) {
		if beat.Tick != 1 || beat.Delta != time.Second/60 {
			t.Errorf("%s has the beat %+v, want the first update's", event, beat)
		}
		log.note(event)
	}
	h := newHarness(t, testPlugin{name: "game", init: func(configurator *kernel.Configurator) {
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			noteBeat("ReactEvent", event.Beat)
			return event, in
		})
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			noteBeat("DeclareEvent", event.Beat)
			return event, in
		})
	}})

	h.Step()

	if notes := log.takeNotes(); !slices.Equal(notes, []string{"ReactEvent", "DeclareEvent"}) {
		t.Errorf("an update published %v, want both events, in turn", notes)
	}
}

// Each declarer waits for the other to have started, so neither ends where they run
// one after another.
func TestDeclarersRunBesideEachOther(t *testing.T) {
	started := [2]chan struct{}{make(chan struct{}, 1), make(chan struct{}, 1)}
	makeDeclarer := func(index int) func(tree tree) {
		return func(tree tree) {
			started[index] <- struct{}{}
			select {
			case <-started[1-index]:
			case <-time.After(rendertest.Timeout / 2):
				t.Errorf("declarer %d ran alone", index)
			}
			tree.Add(0, tree.NewElement().ID(gameID(index)).Width(10).Height(10))
		}
	}
	h := newHarness(t, makeDeclaringPlugin(makeDeclarer(0), makeDeclarer(1)))

	h.Step()

	expectRect(t, h, 0, m.Rect{Width: 10, Height: 10})
	expectRect(t, h, 1, m.Rect{Width: 10, Height: 10})
}

func TestAReactingTaskNotJoinedIsNotWaitedFor(t *testing.T) {
	release := make(chan struct{})
	h := newHarness(t, testPlugin{name: "game", init: func(configurator *kernel.Configurator) {
		wait := configurator.RegisterTask0(func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
			<-release
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			if event.Tick == 1 {
				ex.Schedule(wait, kernel.NoArg{}, event.Ready)
			}
			return event, in
		})
	}})
	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().ID(1).Width(10).Height(10)) })

	h.Step()
	close(release)

	expectRect(t, h, 1, m.Rect{Width: 10, Height: 10})
}

// makeStrayDeclarer answers a plugin whose task declares with declare in an update,
// before ui's handler of it or after, not joined to DeclareEvent.
func makeStrayDeclarer(isAfter bool, declare func(tree tree)) kernel.Plugin {
	return testPlugin{name: "stray", init: func(configurator *kernel.Configurator) {
		task := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, tree tree) kernel.NoResult {
			declare(tree)
			return kernel.NoResult{}
		})
		stray := configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
			return event, ex.Schedule(task, kernel.NoArg{}, in).Handle()
		})
		handlers, _ := configurator.Resource[ui.Handlers]()
		if !isAfter {
			configurator.OrderSubscriptions(stray, handlers.Update)
		}
	}}
}

func TestWhatIsDeclaredOutsideTheEventIsRefusedAndReportedOnce(t *testing.T) {
	for _, outside := range []struct {
		name    string
		isAfter bool
		declare func(tree tree)
	}{
		{"a root before the event", false, func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) }},
		{"a root once layout has begun", true, func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) }},
		{"focus before the event", false, func(tree tree) { tree.Focus(1) }},
		{"focus cleared once layout has begun", true, func(tree tree) { tree.ClearFocus() }},
		{"a camera before the event", false, func(tree tree) { tree.SetCamera(canvas.Camera{Clear: true}) }},
		{"a camera once layout has begun", true, func(tree tree) { tree.SetCamera(canvas.Camera{Clear: true}) }},
		{"a scroll position before the event", false, func(tree tree) { tree.ScrollTo(1, m.Vec2{}) }},
		{"a scroll position once layout has begun", true, func(tree tree) { tree.ScrollTo(1, m.Vec2{}) }},
		{"an element to show before the event", false, func(tree tree) { tree.ScrollIntoView(1) }},
		{"an element to show once layout has begun", true, func(tree tree) { tree.ScrollIntoView(1) }},
		{"editing started before the event", false, func(tree tree) { tree.StartEditing(1) }},
		{"editing started once layout has begun", true, func(tree tree) { tree.StartEditing(1) }},
		{"editing stopped before the event", false, func(tree tree) { tree.StopEditing() }},
		{"a selection before the event", false, func(tree tree) { tree.SetSelection(1, 0, 0) }},
		{"text inserted before the event", false, func(tree tree) { tree.InsertText(1, "x") }},
		{"a character deleted before the event", false, func(tree tree) { tree.DeleteBackward(1) }},
	} {
		t.Run(outside.name, func(t *testing.T) {
			h := newHarness(t, makeStrayDeclarer(outside.isAfter, outside.declare))
			h.ExpectReport(ui.ReportKindDeclaredOutsideEvent)

			h.Step()
			h.Step()

			if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindDeclaredOutsideEvent {
				t.Errorf("reported %v, want the one mistake, once", reports)
			}
			if _, found := h.Rect(1); found {
				t.Error("what was declared outside the event was laid out")
			}
			if cameras := lastFrame(t, h).Cameras; len(cameras) != 0 {
				t.Errorf("the frame was seen through %+v, want no camera set", cameras)
			}
		})
	}
}

// A task measures before the event and once layout has begun too, with elements that
// are no part of what it declares on the event.
func TestMeasureWorksOutsideTheEventAndLeavesNothingBehind(t *testing.T) {
	plugin := testPlugin{name: "game", init: func(configurator *kernel.Configurator) {
		task := configurator.RegisterTask1(func(_ *kernel.Kernel, isEvent bool, tree tree) kernel.NoResult {
			measured := declarePanel(tree, red, 30, 10).ID(2)
			if size := tree.Measure(measured, m.Vec2{X: 100, Y: 100}); size != (m.Vec2{X: 30, Y: 10}) {
				t.Errorf("measured %v, want 30 by 10", size)
			}
			if isEvent {
				tree.Add(0, measured)
			}
			return kernel.NoResult{}
		})
		for _, isAfter := range []bool{false, true} {
			stray := configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
				return event, ex.Schedule(task, false, in).Handle()
			})
			handlers, _ := configurator.Resource[ui.Handlers]()
			if !isAfter {
				configurator.OrderSubscriptions(stray, handlers.Update)
			}
		}
		joinDeclaring(configurator, task, true)
	}}
	h := newHarness(t, plugin)

	h.Step()
	h.Step()

	expectRect(t, h, 2, m.Rect{Width: 30, Height: 10})
	if colors := colorsOf(lastFrame(t, h).Cameras[1]); !slices.Equal(colors, []m.Color{red}) {
		t.Errorf("ui's camera drew %v, want the root alone", colors)
	}
}

func TestAnElementFromAnEarlierUpdatePanicsWhereItIsUsed(t *testing.T) {
	var kept element
	update := 0
	h := newHarness(t)
	h.Declare(func(tree tree) {
		update++
		if update > 1 {
			defer func() {
				if recover() == nil {
					t.Errorf("update %d used the first update's element", update)
				}
			}()
			kept.Width(50)
		}
		kept = declarePanel(tree, red, 10, 10).ID(1)
		tree.Add(0, kept)
	})

	// The second update declares into the other set of elements, and the third into
	// the one the kept element is of.
	h.Step()
	first := kept
	h.Step()
	kept = first
	h.Step()
}

// What is drawn is the tree last laid out, however many frames pass.
func TestFramesWithNoUpdateBetweenThemDrawTheTreeLastLaidOut(t *testing.T) {
	declareCount := 0
	declaring := makeDeclaringPlugin(func(tree tree) {
		declareCount++
		tree.Add(0, declarePanel(tree, red, float32(declareCount), 10))
	})
	h := canvastest.NewHarness(t)
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(20)))
	h.Spawn(nil, nil, input.NewPlugin(), ui.NewPlugin[gameID](), declaring)
	h.OpenWindow(windowSize)

	for range 9 {
		h.Step()
	}

	// An update is a moment longer than three frames.
	if declareCount != 2 {
		t.Fatalf("%d updates declared, want two over nine frames", declareCount)
	}
	var widths []float32
	for _, frame := range h.Frames() {
		for _, camera := range frame.Cameras {
			for _, shape := range shapesOf(camera) {
				widths = append(widths, shape.Rect.Width)
			}
		}
	}
	if want := []float32{1, 1, 1, 2, 2, 2}; !slices.Equal(widths, want) {
		t.Errorf("the frames drew panels %v wide, want %v", widths, want)
	}
}

// A panic in layout leaves the tree it was in as it was declared, and the one drawn.
func TestAnUpdateWhoseLayoutPanicsIsNoPartOfTheNext(t *testing.T) {
	h := newHarness(t)
	h.ExpectError(func(logged error) bool { return strings.Contains(logged.Error(), "past what an int32 holds") })
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) })
	h.Step()
	h.Declare(func(tree tree) { tree.Add(math.MaxInt32, declarePanel(tree, green, 10, 10).ID(2).Layer(1)) })

	h.Step()

	expectRect(t, h, 1, m.Rect{Width: 10, Height: 10})

	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, blue, 10, 10).ID(3)) })
	h.Step()

	if _, found := h.Rect(2); found {
		t.Error("what could not be laid out was laid out in the next update")
	}
	if colors := colorsOf(lastFrame(t, h).Cameras[1]); !slices.Equal(colors, []m.Color{blue}) {
		t.Errorf("drew %v, want the next update's panel alone", colors)
	}
}

func TestAnElementNoLongerDeclaredIsGone(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) })
	h.Step()
	h.Declare(nil)

	h.Step()

	if rect, found := h.Rect(1); found {
		t.Errorf("the element still lies at %+v", rect)
	}
	if cameras := lastFrame(t, h).Cameras; len(cameras) != 0 {
		t.Errorf("the frame was seen through %+v, want no camera set for nothing to draw", cameras)
	}
}
