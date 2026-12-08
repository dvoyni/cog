package ui_test

import (
	"fmt"
	"math"
	"regexp"
	"slices"
	"strings"
	"sync"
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
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
	"github.com/dvoyni/cog/plugins/ui/uitest"
)

type inspection = ui.Inspection[gameID]

type inspectedElement = ui.InspectedElement[gameID]

type inspector = ui.Inspector[gameID]

func TestAnInspectedElementNamesTheCanvasEntriesItDrew(t *testing.T) {
	h := newHarness(t,
		makeDeclaringPlugin(func(tree tree) {
			tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(7)})
			tree.Add(7, declarePanel(tree, blue, 10, 10).ID(5))
			tree.Add(8, declarePanel(tree, green, 10, 10).ID(6))
		}),
		makeCanvasPlugin(func(list canvas.CommandList) { list.DrawShape(canvas.Shape{Tint: blue, Layer: -1}) }),
	)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.Record(func(list canvas.CommandList) { list.DrawShape(canvas.Shape{Tint: red, Layer: -1}) })
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(
			tree.Label(ui.TextParams{Text: "a label"}).ID(1),
			// Drawn after what follows, so the entries are not in the tree's order.
			tree.Visual(barsVisual{}, barParams{left: red, right: green}).ID(2).Layer(1),
			declarePanel(tree, red, 10, 10).ID(3),
			// Cut to nothing.
			tree.Overlay(
				tree.Overlay(declarePanel(tree, red, 10, 10).ID(8).Left(20)).Width(10).Height(10).Left(40),
			).Width(20).Height(10),
			// The grid has no cell for its second child.
			tree.Grid(element{}, declarePanel(tree, red, 10, 10).ID(9)).Columns(1).Rows(1),
			tree.NewElement().ID(10),
		).ID(4).Visual(ui.Color(ui.ColorParams{Color: green})))
	})

	h.Step()

	written := lastInspection(t, h)
	expectEntries := func(id gameID, want ...canvas.InspectedEntry) {
		t.Helper()
		got := findEntries(written, requireInspected(t, written, id))
		isSame := func(one, other canvas.InspectedEntry) bool {
			return one.Kind == other.Kind && one.Shape.Tint == other.Shape.Tint && one.Text.String == other.Text.String
		}
		if !slices.EqualFunc(got, want, isSame) {
			t.Errorf("element %d drew %+v, want %+v", id, got, want)
		}
	}
	shape := func(tint m.Color) canvas.InspectedEntry {
		return canvas.InspectedEntry{Kind: canvas.EntryKindShape, Shape: canvas.Shape{Tint: tint}}
	}
	expectEntries(1, canvas.InspectedEntry{Kind: canvas.EntryKindText, Text: canvas.Text{String: "a label"}})
	expectEntries(2, shape(red), shape(green))
	expectEntries(3, shape(red))
	expectEntries(4, shape(green))
	// Its layer is the default camera's too, so two cameras drew the one entry.
	expectEntries(5, shape(blue))
	expectEntries(6)
	expectEntries(8)
	expectEntries(9)
	expectEntries(10)
}

func TestAnInspectedElementsWindowRectIsWhereThePointerFindsIt(t *testing.T) {
	var texture render.Texture
	h := newHarness(t, makeTextureMaker(&texture), makeDeclaringPlugin(
		func(tree tree) {
			// The window's right half, its middle the origin, twice as large.
			tree.SetCamera(canvas.Camera{Viewport: m.Rect{X: 0.5, Width: 0.5, Height: 1}, Zoom: 2, Layers: canvas.MakeLayer(1)})
			tree.Add(1, declarePanel(tree, red, 10, 10).ID(2))
		},
		func(tree tree) {
			tree.SetCamera(canvas.Camera{Rotation: math.Pi / 2, Layers: canvas.MakeLayer(2)})
			tree.Add(2, declarePanel(tree, red, 40, 10).ID(3))
		},
		func(tree tree) {
			tree.SetCamera(canvas.Camera{Texture: texture})
			tree.Add(3, declarePanel(tree, red, 10, 10).ID(4))
		},
	))
	h.ExpectReport(ui.ReportKindCameraUneven)
	h.Declare(func(tree tree) {
		tree.Add(10, declarePanel(tree, red, 30, 20).ID(1).Left(5).Top(6))
		tree.Add(10, tree.Grid(element{}, declarePanel(tree, red, 10, 10).ID(5)).Columns(1).Rows(1))
	})

	h.Step()

	written := lastInspection(t, h)
	window := written.Trees[0].Window
	expectWindowRect := func(id gameID, want m.Maybe[m.Rect]) {
		t.Helper()
		got, isSeen := requireInspected(t, written, id).WindowRect.Get()
		wanted, isWanted := want.Get()
		if isSeen != isWanted || !isNear(got.X, wanted.X) || !isNear(got.Y, wanted.Y) || !isNear(got.Width, wanted.Width) || !isNear(got.Height, wanted.Height) {
			t.Errorf("element %d is seen at %+v, %v, want %+v, %v", id, got, isSeen, wanted, isWanted)
		}
	}
	expectWindowRect(1, m.Some(m.Rect{X: 5, Y: 6, Width: 30, Height: 20}))
	expectWindowRect(2, m.Some(m.Rect{X: 160, Y: 0, Width: 20, Height: 20}))
	// Turned a quarter, its width lies down the window.
	turned := requireInspected(t, written, 3)
	if rect, _ := turned.WindowRect.Get(); !isNear(rect.Width, 10) || !isNear(rect.Height, 40) {
		t.Errorf("the panel turned a quarter is seen at %+v, want 10 wide and 40 high", rect)
	}
	expectWindowRect(4, m.Maybe[m.Rect]{})
	expectWindowRect(5, m.Maybe[m.Rect]{})
	if requireInspected(t, written, 5).Active {
		t.Error("what its grid has no cell for is active")
	}
	if tree := written.Trees[3]; tree.Window != (platform.Window{}) || !tree.IsVisible || tree.Camera.Texture != texture {
		t.Errorf("the tree in a texture is seen in window %v, %v, through %+v", tree.Window, tree.IsVisible, tree.Camera)
	}
	if window == (platform.Window{}) || written.Trees[1].Window != window {
		t.Errorf("the trees in the window are seen in %v and %v", window, written.Trees[1].Window)
	}
}

func TestAnInspectedTreeHoldsItsCameraScreenAndUpdate(t *testing.T) {
	var beats []metronome.Beat
	h := newHarness(t, testPlugin{name: "beats", init: func(configurator *kernel.Configurator) {
		configurator.Subscribe(func(_ *kernel.Kernel, _ *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
			beats = append(beats, event.Beat)
			return event, in
		})
	}}, makeDeclaringPlugin(func(tree tree) {
		tree.SetCamera(canvas.Camera{Zoom: 2, Order: 5, Layers: canvas.MakeLayer(3)})
		tree.Add(3, declarePanel(tree, red, 10, 10))
	}))
	h.Declare(func(tree tree) { tree.Add(4, declarePanel(tree, red, 10, 10)) })
	h.Step()

	h.Step()

	written := lastInspection(t, h)
	if len(written.Trees) != 2 {
		t.Fatalf("%d trees were written down, want both", len(written.Trees))
	}
	byDefault := written.Trees[0]
	zoomed := written.Trees[1]
	if byDefault.Update != beats[1] || zoomed.Update != beats[1] {
		t.Errorf("the trees were laid out in %+v and %+v, want %+v", byDefault.Update, zoomed.Update, beats[1])
	}
	if want := canvas.MakeLayers(canvas.LayerRange{From: 4, To: math.MaxInt32}); byDefault.Camera.Layers != want || !byDefault.IsVisible {
		t.Errorf("the default camera takes %v, visible: %v, want %v", byDefault.Camera.Layers, byDefault.IsVisible, want)
	}
	if want := (canvas.Camera{Zoom: 2, Order: 5, Layers: canvas.MakeLayer(3)}); zoomed.Camera != want {
		t.Errorf("the tree is seen through %+v, want %+v", zoomed.Camera, want)
	}
	if want := (m.Rect{X: -80, Y: -60, Width: 160, Height: 120}); zoomed.Screen != want || zoomed.PixelsPerUnit != 2 || zoomed.FloatingPointPosition {
		t.Errorf("the tree lies on %+v at %v pixels a unit, floating point: %v", zoomed.Screen, zoomed.PixelsPerUnit, zoomed.FloatingPointPosition)
	}
}

// Nothing of a tree with no window is drawn, and its inspection says so.
func TestATreeSeenNowhereIsInspectedWithNothingDrawn(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil)
	h.Declare(func(tree tree) { tree.Add(0, declarePanel(tree, red, 10, 10).ID(1)) })

	h.Step()

	written := lastInspection(t, h)
	panel := requireInspected(t, written, 1)
	if written.Trees[0].IsVisible || written.Trees[0].Window != (platform.Window{}) || panel.WindowRect.Present() || panel.Entries != (ui.InspectedEntryRange{}) {
		t.Errorf("the tree is visible: %v, in window %v, its panel %+v", written.Trees[0].IsVisible, written.Trees[0].Window, panel)
	}
}

// The default camera has no layer to take, so it is not set.
func TestATreeWithNoVisualIsInspectedAsNotDrawn(t *testing.T) {
	h := newHarness(t)
	h.Declare(func(tree tree) { tree.Add(0, tree.NewElement().ID(1)) })

	h.Step()

	if tree := lastInspection(t, h).Trees[0]; tree.IsVisible {
		t.Errorf("the tree is drawn through %+v", tree.Camera)
	}
}

func TestAReportIsInTheInspectionOfTheFrameItWasLoggedBefore(t *testing.T) {
	h := newHarness(t)
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.Declare(func(tree tree) {
		tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1)})
		tree.Add(0, declarePanel(tree, red, 10, 10))
	})

	h.Step()
	h.Step()

	written := h.Inspections()
	if reports := written[0].Reports; len(reports) != 1 || reports[0].Kind != ui.ReportKindLayerNotTaken {
		t.Errorf("the first frame's inspection holds %v, want the report", reports)
	}
	if !strings.Contains(written[0].String(), "\n  ! "+written[0].Reports[0].Error()+"\n") {
		t.Errorf("the report is not in\n%s", written[0])
	}
	if reports := written[1].Reports; len(reports) != 0 {
		t.Errorf("the second frame's inspection holds %v, want none", reports)
	}
}

// inspectionUser asks for inspections and reads them, as a tool does: in the update and in
// the frame of the beats it is told, and outside its event's jobs too. Its plugin is a
// test's.
type inspectionUser struct {
	// askInUpdate and askInFrame are the beats in which it asks as the update reacts and
	// as the frame is recorded, once ui has drawn, and askCanvasInFrame that in which it
	// asks canvas alone.
	askInUpdate, askInFrame, askCanvasInFrame uint64
	// delivered takes each inspection, and late what reading one later answered.
	delivered chan inspection
	late      chan error
	// mutex guards last, the event that delivered the last inspection, which its handler
	// writes and the frame's reads, each in the job of the task publishing its event, and
	// readLate, whether the frame's has had it read late.
	mutex    sync.Mutex
	last     ui.InspectedEvent
	readLate bool
}

func newInspectionUser() *inspectionUser {
	return &inspectionUser{delivered: make(chan inspection, 8), late: make(chan error, 8)}
}

// subscribe is the init of the plugin that does what it is told.
func (u *inspectionUser) subscribe(configurator *kernel.Configurator) {
	ask := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, inspector inspector) kernel.NoResult {
		inspector.RequestInspection()
		return kernel.NoResult{}
	})
	askCanvas := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, assets canvas.Assets) kernel.NoResult {
		assets.RequestInspection()
		return kernel.NoResult{}
	})
	read := configurator.RegisterTask1(func(k *kernel.Kernel, event ui.InspectedEvent, inspector inspector) kernel.NoResult {
		written, err := inspector.ReadInspection(event)
		if err != nil {
			k.Logger().LogErr(err)
		}
		u.delivered <- written
		return kernel.NoResult{}
	})
	readLate := configurator.RegisterTask1(func(_ *kernel.Kernel, event ui.InspectedEvent, inspector inspector) kernel.NoResult {
		_, err := inspector.ReadInspection(event)
		u.late <- err
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		if event.Tick == u.askInUpdate {
			return event, ex.Join(in, ex.Schedule(ask, kernel.NoArg{}, event.Ready).Handle())
		}
		return event, in
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
		out := in
		if event.Tick == u.askInFrame {
			out = ex.Join(out, ex.Schedule(ask, kernel.NoArg{}, in, event.Ready).Handle())
		}
		if event.Tick == u.askCanvasInFrame {
			out = ex.Join(out, ex.Schedule(askCanvas, kernel.NoArg{}, event.Ready).Handle())
		}
		// The inspection is read late at the first frame two or more after the one it
		// inspected, once it was delivered, which on a busy machine is as late as that.
		u.mutex.Lock()
		last := u.last
		late := last != (ui.InspectedEvent{}) && !u.readLate && event.Tick >= last.Beat.Tick+2
		u.readLate = u.readLate || late
		u.mutex.Unlock()
		if late {
			out = ex.Join(out, ex.Schedule(readLate, last, event.Ready).Handle())
		}
		return event, out
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent) (ui.InspectedEvent, kernel.JobHandle) {
		u.mutex.Lock()
		u.last = event
		u.mutex.Unlock()
		return event, ex.Schedule(read, event, in).Handle()
	})
}

// receive answers the inspection delivered next.
func (u *inspectionUser) receive(t *testing.T) inspection {
	t.Helper()
	select {
	case written := <-u.delivered:
		return written
	case <-time.After(rendertest.Timeout):
		t.Fatalf("no inspection was delivered in %v", rendertest.Timeout)
		return inspection{}
	}
}

// Updates are three frames apart here, so no layout comes between the request and the frame.
func TestAFrameIsInspectedWithNoUpdateBeforeIt(t *testing.T) {
	user := newInspectionUser()
	user.askInFrame = 4
	h := canvastest.NewHarness(t)
	h.RecordNothing()
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(20)))
	h.Spawn(nil, nil, input.NewPlugin(), ui.NewPlugin[gameID](), testPlugin{name: "inspection user", init: user.subscribe})
	h.OpenWindow(windowSize)

	for range 10 {
		h.Step()
	}

	// ui had drawn frame 4 when it was asked, and canvas is asked with it.
	if written := user.receive(t); written.Beat.Tick != 5 || written.Canvas.Beat != written.Beat {
		t.Errorf("ui inspected frame %d and canvas %d, want 5", written.Beat.Tick, written.Canvas.Beat.Tick)
	}
}

// The harness asks for nothing here, so what is asked is the plugin's own.
// maxInspectionSteps is how many frames a test steps at most for an inspection to be
// delivered: a guard against one never delivered, far past the GPU's readback.
const maxInspectionSteps = 100

func TestAFrameAskedForIsInspectedByUICanvasAndRenderAlike(t *testing.T) {
	for _, test := range []struct {
		name string
		ask  func(user *inspectionUser)
		// earliest and latest are the frames that may be inspected.
		earliest, latest uint64
	}{
		{"in an update", func(user *inspectionUser) { user.askInUpdate = 3 }, 3, 3},
		{"while a frame is recorded", func(user *inspectionUser) { user.askInFrame = 3 }, 4, 4},
		// Canvas and render inspect frame 3, which ui had drawn when it was asked, so ui
		// asks canvas again once that one is delivered, which follows the GPU's readback: a
		// later frame, how much later RequestInspection leaves open.
		{"while canvas inspects an earlier frame", func(user *inspectionUser) {
			user.askCanvasInFrame = 2
			user.askInFrame = 3
		}, 4, math.MaxUint64},
	} {
		t.Run(test.name, func(t *testing.T) {
			user := newInspectionUser()
			test.ask(user)
			h := uitest.NewHarness[gameID](t)
			h.RecordNothing()
			h.Spawn(nil, nil, nil, testPlugin{name: "inspection user", init: user.subscribe})
			h.OpenWindow(windowSize)
			width := float32(0)
			h.Declare(func(tree tree) {
				width++
				tree.Add(0, declarePanel(tree, red, width, 10).ID(1))
			})

			// Frames are stepped until the inspection is delivered, which follows the GPU's
			// readback, at least eight, and two more, the first of which reads it late.
			for step := 0; step < 8 || len(user.delivered) == 0; step++ {
				if step == maxInspectionSteps {
					t.Fatalf("no inspection was delivered in %d frames", maxInspectionSteps)
				}
				h.Step()
			}
			h.Step()
			h.Step()

			written := user.receive(t)
			if written.Canvas.Beat != written.Beat || written.Canvas.Render.Beat != written.Beat {
				t.Errorf("ui inspected frame %d, canvas %d and render %d", written.Beat.Tick, written.Canvas.Beat.Tick, written.Canvas.Render.Beat.Tick)
			}
			if written.Beat.Tick < test.earliest || written.Beat.Tick > test.latest {
				t.Errorf("frame %d was inspected, want %d to %d", written.Beat.Tick, test.earliest, test.latest)
			}
			// The trees are the frame's: each update declares the panel a point wider.
			panel := requireInspected(t, written, 1)
			entries := findEntries(written, panel)
			if len(entries) != 1 || entries[0].Shape.Rect != panel.Box || panel.Box.Width != float32(written.Trees[0].Update.Tick) {
				t.Errorf("the panel of update %d, at %+v, drew %+v", written.Trees[0].Update.Tick, panel.Box, entries)
			}
			if len(user.delivered) != 0 {
				t.Errorf("%d more inspections were delivered, want none", len(user.delivered))
			}
			select {
			case err := <-user.late:
				if err == nil {
					t.Error("the inspection was read once its event's jobs had run")
				}
			case <-time.After(rendertest.Timeout):
				t.Errorf("no inspection was read late in %v", rendertest.Timeout)
			}
		})
	}
}

func TestAnInspectionsStringWritesTheTreesWithWhereEachElementIsSeenAndWhatItDrew(t *testing.T) {
	h := uitest.NewHarness[gameID](t)
	h.Spawn(nil, nil, nil, makeDeclaringPlugin(
		func(tree tree) {
			tree.SetCamera(canvas.Camera{Zoom: 2, Order: 5})
			tree.Add(3, tree.NewElement().ID(9))
		},
		func(tree tree) { tree.SetCamera(canvas.Camera{Viewport: m.Rect{X: 2, Width: 1, Height: 1}}) },
	))
	window := h.OpenWindow(windowSize)
	h.Declare(func(tree tree) {
		tree.Add(0, tree.Vertical(
			declarePanel(tree, red, 30, 10).ID(2),
			tree.Visual(barsVisual{}, barParams{left: red, right: green}),
		).ID(1).Padding(4))
	})

	h.Step()

	// ui's command list is the second, after the harness's.
	want := strings.ReplaceAll(`frame 1

  tree 0, laid out in update 1, seen in window {1} by a camera of order 2147483646 and layers 0–2147483646
    screen (0, 0) 320×240, 1 px/unit
    vertical id 1 at (0, 0) 48×28, content box (4, 4) 40×20, layer 0, drawn 0
        · PaddingTop(4) PaddingRight(4) PaddingBottom(4) PaddingLeft(4)
        · SIZES
        · in its window at (0, 0) 48×28
      overlay id 2 at (4, 4) 30×10, layer 0, drawn 1
          · Visual(ui.colorVisual, ui.ColorParams) Width(30) Height(10)
          · SIZES
          · in its window at (4, 4) 30×10
          · drew canvas entry 0 of command list 1
      overlay at (4, 14) 40×10, layer 0, drawn 2
          · Visual(ui_test.barsVisual, ui_test.barParams)
          · SIZES
          · in its window at (4, 14) 40×10
          · drew canvas entries 1–2 of command list 1

  tree 1, laid out in update 1, seen in window {1} by a camera of order 5 and every layer not claimed
    screen (-80, -60) 160×120, 2 px/unit
    overlay id 9 at (-80, -60) 0×0, layer 3, drawn 0
        · SIZES
        · in its window at (0, 0) 0×0

  tree 2, laid out in update 1, not drawn
    screen (0, 0) 0×0, 1 px/unit
`, "{1}", fmt.Sprint(window))
	// Sizes are libs/ui's to write.
	got := regexp.MustCompile(`(?m)· (content|visual) .*$`).ReplaceAllString(lastInspection(t, h).String(), "· SIZES")
	if got != want {
		t.Errorf("wrote\n%s\nwant\n%s", got, want)
	}
}

// Inspecting, like the rest, runs beside the update, which lays out and reports, and
// beside other tasks that ask.
func TestAnInspectionShowsWhatIsDraggedAsItIsDragged(t *testing.T) {
	var position m.Vec2
	h, window := newWindowHarness(t, makeReadingPlugin(func(interactions interactions) {
		if drag, ok := interactions.Has(1, ui.InteractionDrag, ui.ButtonLeft); ok {
			position = position.Add(drag.Movement)
		}
	}))
	h.Declare(func(tree tree) {
		tree.Add(0, declarePanel(tree, red, 20, 20).ID(1).Draggable().Cursor(ui.CursorShapeMove).Left(position.X).Top(position.Y))
		tree.Add(0, declarePanel(tree, green, 20, 20).ID(2).Left(100))
	})
	h.Step()
	h.Drag(1, platform.Point{X: 30, Y: 8})

	h.Step()

	written := lastInspection(t, h)
	dragged := requireInspected(t, written, 1)
	if !dragged.Declaration.Draggable || dragged.Declaration.Cursor != m.Some(ui.CursorShapeMove) {
		t.Errorf("the dragged element was declared as %+v, want it draggable with its cursor", dragged.Declaration)
	}
	if dragged.VisualStates != ui.VisualStateFlagPressed|ui.VisualStateFlagHovered || dragged.WindowRect != m.Some(m.Rect{X: 30, Y: 8, Width: 20, Height: 20}) {
		t.Errorf("the dragged element is in states %b at %+v, want it pressed, and hovered where it was dragged to", dragged.VisualStates, dragged.WindowRect)
	}
	if text := written.String(); !strings.Contains(text, "Draggable()") || !strings.Contains(text, "Cursor(CursorShapeMove)") {
		t.Errorf("the inspection does not write the drag's calls:\n%s", text)
	}
	if other := requireInspected(t, written, 2).Declaration; other.Draggable || other.Cursor.Present() {
		t.Errorf("the other element was declared as %+v, want neither", other)
	}

	// The frame in which the hold is lost shows it.
	h.SetFocused(window, false)
	h.Step()
	if states := requireInspected(t, lastInspection(t, h), 1).VisualStates; states != ui.VisualStateFlagHovered {
		t.Errorf("once the hold is lost the element is in states %b", states)
	}
}

// Every lock of an inspector's is a read that neither the update nor the frame writes.
func TestAnInspectorHeldHoldsUpNeitherTheUpdateNorTheFrame(t *testing.T) {
	asked := make(chan struct{}, 1)
	proceed := make(chan struct{})
	gaveUp := make(chan struct{}, 1)
	h := newHarness(t, testPlugin{name: "holder", init: func(configurator *kernel.Configurator) {
		hold := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, inspector inspector) kernel.NoResult {
			inspector.RequestInspection()
			asked <- struct{}{}
			select {
			case <-proceed:
			case <-time.After(rendertest.Timeout / 4):
				gaveUp <- struct{}{}
			}
			return kernel.NoResult{}
		})
		// Not joined, so the update does not wait for it.
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			if event.Tick == 2 {
				ex.Schedule(hold, kernel.NoArg{})
			}
			return event, in
		})
	}})
	width := float32(0)
	h.Declare(func(tree tree) {
		width++
		tree.Add(0, declarePanel(tree, red, width, 10).ID(1))
	})
	h.Step()
	h.Step()
	<-asked

	h.Step()

	if len(gaveUp) > 0 {
		t.Fatal("a step waited for a job holding an inspector")
	}
	close(proceed)
	written := lastInspection(t, h)
	if entries := findEntries(written, requireInspected(t, written, 1)); len(entries) != 1 || entries[0].Shape.Rect.Width != 3 {
		t.Errorf("the third step drew %+v, want its own panel", entries)
	}
}

func TestInspectionsAreAskedForAndReadWhileTheUpdateAndTheFrameRun(t *testing.T) {
	var readCount, declareCount atomic.Int64
	asker := testPlugin{name: "asker", init: func(configurator *kernel.Configurator) {
		ask := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, inspector inspector) kernel.NoResult {
			inspector.RequestInspection()
			return kernel.NoResult{}
		})
		read := configurator.RegisterTask1(func(k *kernel.Kernel, event ui.InspectedEvent, inspector inspector) kernel.NoResult {
			written, err := inspector.ReadInspection(event)
			switch {
			case err != nil:
				k.Logger().LogErr(err)
			case written.Canvas.Beat != written.Beat:
				t.Errorf("the inspection of frame %d holds canvas's of frame %d", written.Beat.Tick, written.Canvas.Beat.Tick)
			}
			readCount.Add(1)
			return kernel.NoResult{}
		})
		// Not joined, so they overlap what follows.
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event canvas.FrameEvent) (canvas.FrameEvent, kernel.JobHandle) {
			ex.Schedule(ask, kernel.NoArg{})
			return event, in
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
			ex.Schedule(ask, kernel.NoArg{})
			return event, in
		})
		configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.InspectedEvent) (ui.InspectedEvent, kernel.JobHandle) {
			return event, ex.Join(ex.Schedule(read, event, in).Handle(), ex.Schedule(read, event, in).Handle())
		})
	}}
	declaring := makeDeclaringPlugin(func(tree tree) {
		// Each update shows an element on another layer its camera does not take.
		tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(0)})
		tree.Add(0, declarePanel(tree, red, 10, 10).ID(1))
		tree.Add(int32(declareCount.Add(1)), declarePanel(tree, red, 10, 10).ID(2))
	})
	h := canvastest.NewHarness(t)
	h.RecordNothing()
	h.ExpectError(func(logged error) bool { return strings.Contains(logged.Error(), "which its camera does not take") })
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.Variable()))
	h.Spawn(nil, nil, input.NewPlugin(), ui.NewPlugin[gameID](), asker, declaring)
	h.OpenWindow(windowSize)

	for range 60 {
		h.Step()
	}

	if readCount.Load() == 0 {
		t.Error("no inspection was read")
	}
}

// lastInspection answers the inspection of the frame the last Step drew.
func lastInspection(t testing.TB, h *uitest.Harness[gameID]) inspection {
	t.Helper()
	inspections := h.Inspections()
	if len(inspections) == 0 {
		t.Fatal("no frame was inspected")
	}
	return inspections[len(inspections)-1]
}

// requireInspected answers the first element with id of written.
func requireInspected(t testing.TB, written inspection, id gameID) inspectedElement {
	t.Helper()
	for _, tree := range written.Trees {
		for _, element := range tree.Elements {
			if elementID, hasID := element.ID.Get(); hasID && elementID == id {
				return element
			}
		}
	}
	t.Fatalf("no element %d is in\n%s", id, written)
	return inspectedElement{}
}

// findEntries answers the entries of written's canvas inspection that element names, in
// the order they were recorded, once for all the cameras they are seen through.
func findEntries(written inspection, element inspectedElement) []canvas.InspectedEntry {
	var found []canvas.InspectedEntry
	for _, camera := range written.Canvas.Cameras {
		entries := slices.Clone(camera.Culled)
		for _, batch := range camera.Batches {
			entries = append(entries, batch.Entries...)
		}
		for _, entry := range entries {
			if entry.CommandListIndex == element.Entries.CommandListIndex && entry.IndexInCommandList >= element.Entries.From && entry.IndexInCommandList < element.Entries.To {
				found = append(found, entry)
			}
		}
	}
	slices.SortFunc(found, func(one, other canvas.InspectedEntry) int { return one.IndexInCommandList - other.IndexInCommandList })
	return slices.CompactFunc(found, func(one, other canvas.InspectedEntry) bool {
		return one.IndexInCommandList == other.IndexInCommandList
	})
}
