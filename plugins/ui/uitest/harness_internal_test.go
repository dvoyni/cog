package uitest

import (
	"runtime"
	"slices"
	"strings"
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/ui"
)

// itemID is the test screens' type of element IDs, which may hold pointers.
type itemID struct{ name string }

func TestDeclaresFunctionRunsOnEveryUpdateUntilReplaced(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	if rect, found := h.Rect(itemID{"first"}); found {
		t.Errorf("before the first step the element lies at %+v", rect)
	}
	declareCount := 0
	h.Declare(func(tree ui.Tree[itemID]) {
		declareCount++
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"first"}).Width(float32(10*declareCount)).Height(5))
	})

	h.Step()
	h.Step()

	if rect, found := h.Rect(itemID{"first"}); !found || rect != (m.Rect{Width: 20, Height: 5}) {
		t.Errorf("after two updates the element lies at %+v, found %v, want the second's", rect, found)
	}
	if frames := h.Frames(); len(frames) != 2 || declareCount != 2 {
		t.Errorf("two steps drew %d frames over %d updates, want one each", len(frames), declareCount)
	}

	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"second"})) })
	h.Step()

	_, firstFound := h.Rect(itemID{"first"})
	_, secondFound := h.Rect(itemID{"second"})
	if firstFound || !secondFound {
		t.Errorf("after the function was replaced, the first element was found: %v, the second: %v", firstFound, secondFound)
	}
}

// What the fake devices are given before a Step is input's by its update.
func TestInputIsProcessedInAnUpdateBeforeUIsHandlerOfIt(t *testing.T) {
	var heldWhileReacting, connectedWhileReacting bool
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil, reactingPlugin{react: func(state *input.State) {
		heldWhileReacting = state.IsHeld(input.KeyMouseLeft)
		for range state.Gamepads() {
			connectedWhileReacting = true
		}
	}})
	window := h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.KeyboardMouse().MovePointer(window, platform.Point{X: 10, Y: 10})
	h.KeyboardMouse().PressKey(window, input.KeyMouseLeft)
	h.gamepads.Connect(input.GamepadTypeXbox, "gamepad")

	h.Step()

	if !heldWhileReacting || !connectedWhileReacting {
		t.Errorf("as the game reacted, the button was held: %v, and a gamepad connected: %v, want both", heldWhileReacting, connectedWhileReacting)
	}
}

func TestAReportExpectedFailsNothingAndIsKept(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.ExpectReport(ui.ReportKindLayerNotTaken)
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(1)})
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}))
	})

	h.Step()

	if reports := h.Reports(); len(reports) != 1 || reports[0].Kind != ui.ReportKindLayerNotTaken {
		t.Errorf("the harness kept %v, want the one report", reports)
	}
}

func TestUIIsSpawnedWithTheConfigGiven(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, &ui.Config{FloatingPointPosition: true})
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"half"}).Width(0.5).Height(1)) })

	h.Step()

	if rect, _ := h.Rect(itemID{"half"}); rect.Width != 0.5 {
		t.Errorf("the element is %v wide, want the half a pixel it was set to", rect.Width)
	}
}

func TestAClickByIDIsToldOfInTheNextStepsUpdate(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"button"}).Left(100).Top(50).Width(20).Height(10))
	})
	h.Step()
	h.Click(itemID{"button"})
	if updates := h.Interactions(); len(updates) != 1 {
		t.Fatalf("before the step, %d updates are kept, want the one", len(updates))
	}

	h.Step()

	var kinds []ui.InteractionKind
	for _, interaction := range h.Interactions()[1] {
		kinds = append(kinds, interaction.Kind)
		if interaction.ID != (itemID{"button"}) || interaction.Position != (m.Vec2{X: 110, Y: 55}) {
			t.Errorf("told of %+v, want it at the button's middle", interaction)
		}
	}
	want := []ui.InteractionKind{ui.InteractionDown, ui.InteractionUp, ui.InteractionClick, ui.InteractionIn, ui.InteractionHover}
	if !slices.Equal(kinds, want) {
		t.Errorf("the click is told of as %v, want %v", kinds, want)
	}
}

// The field is clicked only where it is not edited.
func TestTypingByIDClicksAFieldAndTypesIntoIt(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.Add(0,
			tree.TextField(itemID{"field"}, ui.TextParams{Text: "a"}).Width(50),
			tree.TextField(itemID{"other"}, ui.TextParams{}).Width(50).Top(100),
		)
	})
	h.Step()
	expectTold := func(want ...ui.InteractionKind) {
		t.Helper()
		h.Step()
		updates := h.Interactions()
		var kinds []ui.InteractionKind
		for _, told := range updates[len(updates)-1] {
			isOther := told.Kind == ui.InteractionIn || told.Kind == ui.InteractionHover || told.Kind == ui.InteractionOut
			if !isOther {
				kinds = append(kinds, told.Kind)
			}
			if told.Kind == ui.InteractionEdit && told.Text != "ab" && told.Text != "b" {
				t.Errorf("told of the text %q", told.Text)
			}
		}
		if !slices.Equal(kinds, want) {
			t.Errorf("told of %v, want %v", kinds, want)
		}
	}
	press := []ui.InteractionKind{ui.InteractionDown, ui.InteractionEditStart, ui.InteractionUp, ui.InteractionClick, ui.InteractionFocusIn}

	h.Type(itemID{"field"}, "b")
	expectTold(append(press, ui.InteractionEdit)...)
	if id, isEditing := h.Editing(window); !isEditing || id != (itemID{"field"}) {
		t.Errorf("%v is edited (one is: %v)", id, isEditing)
	}
	h.Type(itemID{"field"}, "b")
	expectTold(ui.InteractionEdit)
	h.Type(itemID{"other"}, "b")
	expectTold(append([]ui.InteractionKind{ui.InteractionEditEnd, ui.InteractionFocusOut}, append(press, ui.InteractionEdit)...)...)
	h.Declare(nil)
	h.Step()
	h.Step()
	if id, isEditing := h.Editing(window); isEditing {
		t.Errorf("%v is edited though it is gone", id)
	}
}

func TestAHoverByIDIsToldOfUntilThePointerIsElsewhere(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(declareDragged)
	h.Step()
	h.Hover(itemID{"slot"})
	h.Step()
	h.Step()
	h.Hover(itemID{"dragged"})
	h.Step()

	makeHovering := func(name string, kind ui.InteractionKind, x float32, rect m.Rect) ui.Interaction[itemID] {
		return ui.Interaction[itemID]{ID: itemID{name}, Kind: kind, Button: ui.ButtonNone, Position: m.Vec2{X: x, Y: 5}, Rect: rect}
	}
	slot := m.Rect{X: 100, Width: 20, Height: 10}
	dragged := m.Rect{Width: 20, Height: 10}
	want := []ui.Interaction[itemID]{
		makeHovering("slot", ui.InteractionIn, 110, slot),
		makeHovering("slot", ui.InteractionHover, 110, slot),
		makeHovering("slot", ui.InteractionHover, 110, slot),
		makeHovering("slot", ui.InteractionOut, 10, slot),
		makeHovering("dragged", ui.InteractionIn, 10, dragged),
		makeHovering("dragged", ui.InteractionHover, 10, dragged),
	}
	if told := slices.Concat(h.Interactions()...); !slices.Equal(told, want) {
		t.Errorf("told of %+v, want %+v", told, want)
	}
}

// declareDragged declares what is dragged and, 100 to its right, what it is dropped on, both
// 20 by 10.
func declareDragged(tree ui.Tree[itemID]) {
	tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"dragged"}).Width(20).Height(10).Draggable().Cursor(ui.CursorShapeMove))
	tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"slot"}).Left(100).Width(20).Height(10))
}

func TestADragByIDIsOnUntilDropped(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	window := h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(declareDragged)
	h.Step()
	h.Drag(itemID{"dragged"}, platform.Point{X: 10, Y: 20})
	h.Step()
	if shape := h.CursorShape(window); shape != platform.CursorShapeMove {
		t.Errorf("while it is dragged the cursor's shape is %d", shape)
	}
	h.Step()
	h.Drop()
	h.Step()
	if shape := h.CursorShape(window); shape != platform.CursorShapeDefault {
		t.Errorf("once dropped beside it the cursor's shape is %d", shape)
	}
	h.DragOnto(itemID{"dragged"}, itemID{"slot"})
	h.Step()
	h.Drop()
	h.Step()

	var kinds []ui.InteractionKind
	for _, interaction := range slices.Concat(h.Interactions()...) {
		kinds = append(kinds, interaction.Kind)
	}
	want := []ui.InteractionKind{
		ui.InteractionDown, ui.InteractionDragStart, ui.InteractionDrag, ui.InteractionDrag, ui.InteractionDragEnd, ui.InteractionUp,
		ui.InteractionDown, ui.InteractionIn, ui.InteractionHover, ui.InteractionDragStart, ui.InteractionDrag,
		ui.InteractionDragEnd, ui.InteractionUp, ui.InteractionHover,
	}
	if !slices.Equal(kinds, want) {
		t.Errorf("the drags are told of as %v, want %v", kinds, want)
	}
	first := h.Interactions()[1][2]
	last := h.Interactions()[5][0]
	if first.Position != (m.Vec2{X: 20, Y: 25}) || last.Position != (m.Vec2{X: 110, Y: 5}) || last.DropTarget != m.Some(itemID{"slot"}) {
		t.Errorf("the first drag is told of as %+v, and the second's end as %+v", first, last)
	}
}

func TestTheFocusIsTakenAwayForTheWindowAndTheKeysAlike(t *testing.T) {
	var isHeld bool
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil, reactingPlugin{react: func(state *input.State) { isHeld = state.IsHeld(input.KeyMouseLeft) }})
	window := h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(declareDragged)
	h.Step()
	h.Drag(itemID{"dragged"}, platform.Point{})
	h.Step()
	if !isHeld {
		t.Fatal("the button is not held")
	}

	h.SetFocused(window, false)
	h.Step()

	told := h.Interactions()[2]
	if isHeld || len(told) != 2 || told[0].Kind != ui.InteractionCancel || told[1].Kind != ui.InteractionHover {
		t.Errorf("without the focus the button is held: %v, told of %+v", isHeld, told)
	}
}

// A click on an element through a camera of another scale lands at its middle too, and one
// on a disabled element reaches it.
func TestAClickByIDGoesWhereItsCameraShowsTheElementAndToADisabledOne(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.SetCamera(canvas.Camera{Zoom: 2})
		tree.Add(0, tree.ColorPanel(ui.ColorParams{}).ID(itemID{"button"}).Right(0).Bottom(0).Width(10).Height(10).
			State(ui.VisualStateFlagDisabled, 0))
	})
	h.Step()

	_, position, err := h.findPointerPlace(itemID{"button"})

	if err != nil || position != (platform.Point{X: 310, Y: 230}) {
		t.Errorf("the pointer would be at %v, %v", position, err)
	}
}

func TestAClickByIDThatSomethingElseOrNothingWouldGetIsAnError(t *testing.T) {
	makePanel := func(tree ui.Tree[itemID]) ui.Element[itemID] {
		return tree.ColorPanel(ui.ColorParams{}).Width(20).Height(20)
	}
	cases := []struct {
		name    string
		declare func(tree ui.Tree[itemID])
		want    string
	}{
		{"not declared", func(tree ui.Tree[itemID]) {}, "has been laid out"},
		{"covered by another", func(tree ui.Tree[itemID]) {
			tree.Add(0, makePanel(tree).ID(itemID{"button"}), makePanel(tree).ID(itemID{"cover"}))
		}, "cover"},
		{"covered by one with no ID", func(tree ui.Tree[itemID]) {
			tree.Add(0, makePanel(tree).ID(itemID{"button"}), makePanel(tree))
		}, "no ID"},
		{"a child's", func(tree ui.Tree[itemID]) {
			tree.Add(0, tree.Vertical(makePanel(tree).ID(itemID{"child"})).ID(itemID{"button"}))
		}, "child"},
		{"cut away", func(tree ui.Tree[itemID]) {
			tree.Add(0, tree.Overlay(makePanel(tree).ID(itemID{"button"}).Left(15)).Width(20).Height(20))
		}, "cut away"},
		{"off the screen", func(tree ui.Tree[itemID]) {
			tree.Add(0, makePanel(tree).ID(itemID{"button"}).Left(400))
		}, "off the screen"},
		{"letting it through", func(tree ui.Tree[itemID]) {
			tree.Add(0, makePanel(tree).ID(itemID{"button"}).IgnoreHitTest())
		}, "ignores hit tests"},
		{"in no window", func(tree ui.Tree[itemID]) {
			tree.SetCamera(canvas.Camera{Viewport: m.Rect{Width: 1e-9, Height: 1e-9}})
			tree.Add(0, makePanel(tree).ID(itemID{"button"}))
		}, "takes no pointer"},
	}
	for _, test := range cases {
		t.Run(test.name, func(t *testing.T) {
			h := NewHarness[itemID](t)
			h.Spawn(nil, nil, nil)
			h.OpenWindow(platform.Size{Width: 320, Height: 240})
			h.Declare(test.declare)
			if _, _, err := h.findPointerPlace(itemID{"button"}); err == nil || !strings.Contains(err.Error(), "has been laid out") {
				t.Errorf("before the first step, it answered %v", err)
			}
			h.Step()

			if _, _, err := h.findPointerPlace(itemID{"button"}); err == nil || !strings.Contains(err.Error(), test.want) {
				t.Errorf("it answered %v, want an error that says %q", err, test.want)
			}
		})
	}
}

// failingTB is a testing.TB that notes it was failed, and ends the goroutine as a real one
// does.
type failingTB struct {
	testing.TB
	isFailed bool
}

func (f *failingTB) Helper() {}

func (f *failingTB) Fatalf(string, ...any) {
	f.isFailed = true
	runtime.Goexit()
}

func (f *failingTB) Fatal(...any) {
	f.isFailed = true
	runtime.Goexit()
}

// failsTest answers whether do fails the test h runs under, which goes on all the same.
func failsTest(h *Harness[itemID], do func()) bool {
	t := h.t
	failing := &failingTB{TB: t}
	h.t = failing
	done := make(chan struct{})
	go func() {
		defer close(done)
		do()
	}()
	<-done
	h.t = t
	return failing.isFailed
}

// declaringPlugin is a test's plugin with a tree of its own, which declare declares in.
type declaringPlugin struct {
	declare func(tree ui.Tree[itemID])
}

func (declaringPlugin) Name() kernel.PluginName { return "declaring" }

func (declaringPlugin) Dependencies() []kernel.PluginName { return []kernel.PluginName{ui.PluginName} }

func (p declaringPlugin) Init(configurator *kernel.Configurator, _ any) error {
	declare := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, tree ui.Tree[itemID]) kernel.NoResult {
		p.declare(tree)
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.DeclareEvent) (ui.DeclareEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(declare, kernel.NoArg{}, event.Ready).Handle())
	})
	return nil
}

func (declaringPlugin) Start(*kernel.Kernel) error { return nil }

func (declaringPlugin) Stop(*kernel.Kernel) error { return nil }

func (declaringPlugin) Destroy() error { return nil }

func TestWhatThePlayerDoesByIDThatWouldGoAstrayFailsTheTestAndDoesNothing(t *testing.T) {
	var other platform.Window
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil, declaringPlugin{declare: func(tree ui.Tree[itemID]) {
		tree.SetCamera(canvas.Camera{Window: other})
		tree.Add(1, tree.NewElement().ID(itemID{"elsewhere"}).Fill())
	}})
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	other = h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) {
		tree.SetCamera(canvas.Camera{Layers: canvas.MakeLayer(0)})
		declareDragged(tree)
	})
	h.Step()
	for name, do := range map[string]func(){
		"a click":                    func() { h.Click(itemID{"nothing"}) },
		"a hover":                    func() { h.Hover(itemID{"nothing"}) },
		"a drag":                     func() { h.Drag(itemID{"nothing"}, platform.Point{X: 10}) },
		"a drag onto nothing":        func() { h.DragOnto(itemID{"dragged"}, itemID{"nothing"}) },
		"a drag of nothing":          func() { h.DragOnto(itemID{"nothing"}, itemID{"slot"}) },
		"a drag onto another window": func() { h.DragOnto(itemID{"dragged"}, itemID{"elsewhere"}) },
		"a drop":                     func() { h.Drop() },
		"typing":                     func() { h.Type(itemID{"nothing"}, "text") },
	} {
		isFailed := failsTest(h, do)

		h.Step()

		updates := h.Interactions()
		if told := updates[len(updates)-1]; !isFailed || len(told) != 0 {
			t.Errorf("%s failed the test: %v, and was told of as %v", name, isFailed, told)
		}
	}
}

func TestAfterRecordNothingNoInteractionsAreKept(t *testing.T) {
	h := NewHarness[itemID](t)
	h.RecordNothing()
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})

	h.Step()

	if updates := h.Interactions(); len(updates) != 0 {
		t.Errorf("kept %v, want none", updates)
	}
}

// reactingPlugin is a test's plugin whose task calls react with input's state off
// ui.ReactEvent.
type reactingPlugin struct {
	react func(state *input.State)
}

func (reactingPlugin) Name() kernel.PluginName { return "reacting" }

func (reactingPlugin) Dependencies() []kernel.PluginName { return []kernel.PluginName{ui.PluginName} }

func (p reactingPlugin) Init(configurator *kernel.Configurator, _ any) error {
	react := configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*input.State]) kernel.NoResult {
		p.react(state.Get())
		return kernel.NoResult{}
	})
	configurator.Subscribe(func(_ *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event ui.ReactEvent) (ui.ReactEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(react, kernel.NoArg{}, event.Ready).Handle())
	})
	return nil
}

func (reactingPlugin) Start(*kernel.Kernel) error { return nil }

func (reactingPlugin) Stop(*kernel.Kernel) error { return nil }

func (reactingPlugin) Destroy() error { return nil }

func TestEachStepsFrameIsInspectedAndRectReadsTheLast(t *testing.T) {
	h := NewHarness[itemID](t)
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	declareCount := 0
	h.Declare(func(tree ui.Tree[itemID]) {
		declareCount++
		tree.Add(0,
			tree.Grid(tree.NewElement(), tree.NewElement().ID(itemID{"panel"})).Columns(1).Rows(1),
			tree.ColorPanel(ui.ColorParams{}).ID(itemID{"panel"}).Width(float32(10*declareCount)).Height(5),
			tree.ColorPanel(ui.ColorParams{}).ID(itemID{"panel"}).Width(50),
		)
	})

	h.Step()
	h.Step()

	inspections := h.Inspections()
	frames := h.Frames()
	if len(inspections) != 2 || len(frames) != 2 {
		t.Fatalf("two steps inspected %d frames in ui's words and %d in canvas's", len(inspections), len(frames))
	}
	for index, inspection := range inspections {
		if inspection.Beat != frames[index].Beat || inspection.Canvas.Beat != frames[index].Beat {
			t.Errorf("step %d inspected frame %+v, with canvas's of %+v, want %+v", index, inspection.Beat, inspection.Canvas.Beat, frames[index].Beat)
		}
	}
	// The first of the ID that was laid out: the one before has no cell.
	if rect, found := h.Rect(itemID{"panel"}); !found || rect != (m.Rect{Width: 20, Height: 5}) {
		t.Errorf("the panel lies at %+v, found %v, want the second update's", rect, found)
	}
}

func TestAfterRecordNothingNoFrameIsInspectedAndRectStillAnswers(t *testing.T) {
	h := NewHarness[itemID](t)
	h.RecordNothing()
	h.Spawn(nil, nil, nil)
	h.OpenWindow(platform.Size{Width: 320, Height: 240})
	h.Declare(func(tree ui.Tree[itemID]) { tree.Add(0, tree.NewElement().ID(itemID{"panel"}).Width(10).Height(5)) })

	h.Step()

	if inspections := h.Inspections(); len(inspections) != 0 {
		t.Errorf("%d frames were inspected, want none", len(inspections))
	}
	if rect, found := h.Rect(itemID{"panel"}); !found || rect != (m.Rect{Width: 10, Height: 5}) {
		t.Errorf("the panel lies at %+v, found %v", rect, found)
	}
}
