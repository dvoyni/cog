package ui_test

import (
	"strings"
	"sync/atomic"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
)

// makeOverlappingPlugin answers a plugin that, off each frame and joined to nothing,
// measures in a tree of its own, reads where the elements are and changes canvas's
// language, what navigates and how the pointer's presses are read, so all of them run while
// the next update declares and lays out.
func makeOverlappingPlugin(read func(interactions interactions)) kernel.Plugin {
	return testPlugin{name: "overlapping", init: func(configurator *kernel.Configurator) {
		measure := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, tree tree) kernel.NoResult {
			for range 200 {
				tree.Measure(tree.Horizontal(declarePanel(tree, red, 10, 10), tree.Image(ui.SpriteParams{Image: wideImage}), tree.Label(ui.TextParams{Text: sentence, WordWrapping: true})), m.Vec2{X: 100, Y: 100})
			}
			return kernel.NoResult{}
		})
		changeLanguage := configurator.RegisterTask2(func(_ *kernel.Kernel, _ kernel.NoArg, fonts kernel.Write[canvas.FontLibrary], files kernel.Read[platform.FS]) kernel.NoResult {
			library := canvas.ElevateFontLibrary(fonts, files)
			for range 20 {
				library.SetLanguage("en")
				library.SetLanguage("de")
			}
			return kernel.NoResult{}
		})
		bind := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[ui.FocusKeys]) kernel.NoResult {
			ui.ElevateFocusKeys(handle).SetKeys(ui.NavigationNext, input.KeyTab)
			ui.ElevateFocusKeys(handle).SetScrollStick(ui.StickLeft)
			return kernel.NoResult{}
		})
		retune := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Write[interactions]) kernel.NoResult {
			interactions := ui.ElevateInteractions(handle)
			interactions.SetDragThreshold(6)
			interactions.SetLongPressTime(time.Second)
			return kernel.NoResult{}
		})
		readTask := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[interactions]) kernel.NoResult {
			read(handle.Get())
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			ex.Schedule(measure, kernel.NoArg{}, event.Ready)
			ex.Schedule(readTask, kernel.NoArg{}, event.Ready)
			ex.Schedule(changeLanguage, kernel.NoArg{}, event.Ready)
			ex.Schedule(bind, kernel.NoArg{}, event.Ready)
			ex.Schedule(retune, kernel.NoArg{}, event.Ready)
			return event, in
		})
	}}
}

// The update runs on a track of no order with the frame, so declarers, the layout,
// the drawing of the layout before it and what reads both overlap.
func TestDeclaringLayingOutDrawingAndReadingRunTogether(t *testing.T) {
	var foundCount, focusedCount, glidedCount, updateCount atomic.Int64
	var declares []func(tree tree)
	for declarer := range gameID(4) {
		declares = append(declares, func(tree tree) {
			list := tree.Vertical().ID(1000 + declarer)
			for row := range gameID(60) {
				list.Children(declarePanel(tree, red, 10, 1).ID(declarer*100 + row).Focusable())
			}
			// Focus moves as each update is laid out.
			tree.Focus(declarer*100 + gameID(updateCount.Load()%60))
			// Its width changes, so it is laid out anew while the last is drawn.
			width := 60 + float32(updateCount.Add(1)%40)
			// It comes and goes as what keeps focus inside.
			if int(width)%2 == 0 {
				list.KeepFocusInside()
			}
			list.Children(tree.Label(ui.TextParams{Text: sentence, WordWrapping: true}).MaxWidth(width))
			// Its content's length changes, and it is at its end.
			tree.ScrollTo(2000+declarer, m.Vec2{Y: 1000})
			tree.Add(int32(declarer), tree.Vertical(tree.NewElement().Height(width)).ID(2000+declarer).ScrollY().Height(10))
			// It glides to its content's end, which comes nearer and goes further off.
			tree.ScrollIntoView(4000 + declarer)
			tree.Add(int32(declarer), tree.Vertical(tree.NewElement().Height(width), tree.NewElement().ID(4000+declarer)).ID(3000+declarer).ScrollY().Height(10))
			tree.Add(int32(declarer), list, tree.Image(ui.SpriteParams{Image: wideImage, Fit: ui.SpriteContain}))
		})
	}
	read := func(interactions interactions) {
		for _, interaction := range interactions.All() {
			if interaction.Kind != ui.InteractionFocusIn && interaction.Kind != ui.InteractionFocusOut {
				t.Errorf("told of %+v with no input", interaction)
			}
		}
		if interactions.IsPointerTaken(platform.Window{}) {
			t.Error("the pointer was taken with no input")
		}
		if _, found := interactions.Focused(platform.Window{}); found {
			focusedCount.Add(1)
		}
		if _, isInUse := interactions.FocusInUse(); isInUse {
			t.Error("focus was in use with no input")
		}
		for declarer := range gameID(4) {
			if position, furthest, ok := interactions.ScrollPosition(2000 + declarer); ok && (position != furthest || position.Y < 50) {
				t.Errorf("an area is at %v of %v, want its end", position, furthest)
			}
			if position, _, ok := interactions.ScrollPosition(3000 + declarer); ok && position.Y > 0 {
				glidedCount.Add(1)
			}
		}
		for id := range gameID(400) {
			if rect, found := interactions.Rect(id); found && rect.Size() == (m.Vec2{X: 10, Y: 1}) {
				foundCount.Add(1)
			}
		}
	}
	h := canvastest.NewHarness(t)
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.Variable()))
	h.Spawn(nil, nil, input.NewPlugin(), ui.NewPlugin[gameID](), makePicturePlugin(t), makeDeclaringPlugin(declares...), makeOverlappingPlugin(read))
	h.OpenWindow(windowSize)

	for range 60 {
		h.Step()
	}

	if foundCount.Load() == 0 || focusedCount.Load() == 0 || glidedCount.Load() == 0 {
		t.Errorf("%d elements were found while the frames were drawn, focus %d times and what glided %d times",
			foundCount.Load(), focusedCount.Load(), glidedCount.Load())
	}
	drawnCount := 0
	for _, frame := range h.Frames() {
		for _, camera := range frame.Cameras {
			drawnCount += len(shapesOf(camera))
		}
	}
	if drawnCount == 0 || drawnCount%248 != 0 {
		t.Errorf("the frames drew %d panels, labels and pictures, want all 248 of a layout or none", drawnCount)
	}
}

// A field is typed into in each update, its text measured as input is applied, and another one is
// driven by the game, from a tree of its own, while the interactions are read and text is measured by
// jobs that began with the update.
func TestAFieldIsTypedIntoWhileOthersReadAndMeasure(t *testing.T) {
	const stepCount = 40
	const drivenID gameID = 2
	var text string
	var drivenText string
	var editedCount atomic.Int64
	h, window := newWindowHarness(t,
		makeDeclaringPlugin(func(tree tree) {
			tree.Add(0, tree.TextField(1, ui.TextParams{Text: text}).Width(50))
			tree.Add(0, tree.TextField(drivenID, ui.TextParams{Text: drivenText}).Top(50).Width(50).Mask('•').MaxLength(2*stepCount))
		}, func(tree tree) {
			tree.SetSelection(drivenID, len(drivenText), len(drivenText))
			tree.InsertText(drivenID, "abc")
			tree.DeleteBackward(drivenID)
		}),
		makeReadingPlugin(func(interactions interactions) {
			for _, told := range interactions.All() {
				switch {
				case told.Kind != ui.InteractionEdit:
				case told.ID == drivenID:
					drivenText = told.Text
				default:
					text = told.Text
				}
			}
		}),
		testPlugin{name: "beside", init: func(configurator *kernel.Configurator) {
			read := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[interactions]) kernel.NoResult {
				for range 10000 {
					_, isEditing := handle.Get().Editing(platform.Window{})
					if from, to, _ := handle.Get().Selection(1); isEditing && from != to {
						editedCount.Add(1)
					}
				}
				return kernel.NoResult{}
			})
			measure := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, fonts kernel.Read[canvas.FontLibrary]) kernel.NoResult {
				for count := range 100 {
					fonts.Get().Layout(canvas.Text{String: strings.Repeat("ab", count)})
				}
				return kernel.NoResult{}
			})
			configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event metronome.UpdateEvent) (metronome.UpdateEvent, kernel.JobHandle) {
				ex.Schedule(read, kernel.NoArg{})
				ex.Schedule(measure, kernel.NoArg{})
				return event, in
			})
		}},
	)
	h.Step()

	for range stepCount {
		h.KeyboardMouse().PressKey(window, input.KeyEnd)
		h.KeyboardMouse().ReleaseKey(window, input.KeyEnd)
		h.Type(1, "ab")
		h.KeyboardMouse().PressKey(window, input.KeyLeftShift)
		h.KeyboardMouse().PressKey(window, input.KeyLeft)
		h.KeyboardMouse().ReleaseKey(window, input.KeyLeft)
		h.KeyboardMouse().ReleaseKey(window, input.KeyLeftShift)
		h.Step()
	}

	if len(text) != 2*stepCount || editedCount.Load() == 0 {
		t.Errorf("the text is %q, read to be edited, with some of it selected, %d times", text, editedCount.Load())
	}
	// At its length, one is removed and put back.
	if len(drivenText) != 2*stepCount-1 {
		t.Errorf("the text driven is %q", drivenText)
	}
}

// waitingParams are waitingVisual's: the channels it tells and waits on, each but proceed
// with room for one.
type waitingParams struct {
	measured chan struct{}
	proceed  chan struct{}
	gaveUp   chan struct{}
}

// waitingVisual is a visual whose layout waits, the first time, until it may proceed, or
// gives up.
type waitingVisual struct{}

func (waitingVisual) DefaultSize(_ ui.Measurer, params waitingParams) m.Vec2 {
	select {
	case params.measured <- struct{}{}:
		select {
		case <-params.proceed:
		case <-time.After(rendertest.Timeout / 4):
			params.gaveUp <- struct{}{}
		}
	default:
	}
	return m.Vec2{X: 10, Y: 10}
}

func (waitingVisual) Draw(canvas.CommandList, ui.DrawnElement, waitingParams) {}

// The trees are laid out with Interactions unlocked, and only exchanged with those drawn
// under its lock.
func TestInteractionsAreReadWhileALayoutRuns(t *testing.T) {
	params := waitingParams{measured: make(chan struct{}, 1), proceed: make(chan struct{}), gaveUp: make(chan struct{}, 1)}
	var isFirstDone, wasFoundMeanwhile bool
	h := newHarness(t, testPlugin{name: "reader", init: func(configurator *kernel.Configurator) {
		wait := configurator.RegisterTask0(func(*kernel.Kernel, kernel.NoArg) kernel.NoResult {
			for len(params.measured) == 0 {
				time.Sleep(time.Millisecond)
			}
			return kernel.NoResult{}
		})
		read := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, handle kernel.Read[interactions]) kernel.NoResult {
			_, wasFoundMeanwhile = handle.Get().Rect(1)
			close(params.proceed)
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			if isFirstDone {
				ex.Schedule(read, kernel.NoArg{}, ex.Schedule(wait, kernel.NoArg{}).Handle())
			}
			return event, in
		})
	}})
	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().ID(1)) })
	h.Step()
	isFirstDone = true
	h.Declare(func(tree tree) { tree.Add(0, tree.Visual(waitingVisual{}, params).ID(2)) })

	h.Step()

	if len(params.gaveUp) > 0 {
		t.Fatal("Interactions could not be read while the second layout ran")
	}
	if !wasFoundMeanwhile {
		t.Error("while the second layout ran, the first one's element was not found")
	}
	expectRect(t, h, 2, m.Rect{Width: 10, Height: 10})
}

// A task starts a call of ui_inspection beside ui's drawing of each of the first frames, as
// the drawing job writes its frame down for the harness's request: each call is answered by
// the frame it started in, or a later one, never one written down before.
func TestInspectionCallsArmedWhileFramesDrawAreEachAnsweredByAFrameDrawnSince(t *testing.T) {
	const callCount = 4
	agent := newInspectionAgent()
	startedAnswers := make(chan startedInspectionAnswer, callCount)
	var frameCount atomic.Int64
	h := newHarness(t, agent, testPlugin{name: "caller", init: func(configurator *kernel.Configurator) {
		start := configurator.RegisterTask0(func(_ *kernel.Kernel, tick uint64) kernel.NoResult {
			if frameCount.Add(1) <= callCount {
				go func() {
					startedAnswers <- startedInspectionAnswer{tick: tick, answer: agent.call(ui.InspectionRequest{})}
				}()
			}
			return kernel.NoResult{}
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			return event, ex.Join(in, ex.Schedule(start, event.Beat.Tick, event.Ready).Handle())
		})
	}})
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) })

	for range callCount + 2 {
		h.Step()
	}
	// A call's goroutine may arm it only after the last frame stepped, so
	// frames are stepped until every call has answered.
	var answers []startedInspectionAnswer
	deadline := time.After(rendertest.Timeout)
	for len(answers) < callCount {
		select {
		case started := <-startedAnswers:
			answers = append(answers, started)
		case <-deadline:
			t.Fatalf("ui_inspection answered %d of %d calls", len(answers), callCount)
		default:
			h.Step()
		}
	}

	for _, started := range answers {
		answer := started.answer
		if answer.err != nil || answer.response.Tick < started.tick || !strings.HasPrefix(answer.response.Text, "# ui inspection\n") {
			t.Errorf("a call armed while frame %d drew answered beat %d, %v, and the text\n%s\nwant that frame's beat or a later one, and its text", started.tick, answer.response.Tick, answer.err, answer.response.Text)
		}
	}
}

// startedInspectionAnswer is what a call of ui_inspection answered, with the tick of the
// frame it was started in.
type startedInspectionAnswer struct {
	tick   uint64
	answer inspectionAnswer
}
