package uitest

import (
	"errors"
	"fmt"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
)

// Harness runs ui in a real kernel on render's fake GPU, for ui's tests and those
// of the games that use it. It is canvastest's harness, whose calls it keeps, with
// an update track, input with input/headless's keyboard, mouse and gamepads, and ui
// spawned after canvas, a declaring task of its own after ui, and ui's reports expected by
// kind. ID is the game's own type of element IDs.
//
// Step runs one update, which pumps platform's events and processes input before
// ui's own handler of it, and then draws one frame, inspected in ui's and in canvas's
// terms. A second update track panics as it is spawned.
//
// It is strict, as canvastest's is: the test fails on every error the kernel
// logged, unless it is a ui.Report of a kind the test named with ExpectReport, a
// canvas.Report of a kind named with the embedded harness's ExpectReport, or an
// error a match given ExpectError answers true of.
//
// It runs on gfx's recording adapter alone: on the software adapter host binds the
// keyboard and mouse input/headless binds, which fails the spawn.
type Harness[ID comparable] struct {
	*canvastest.Harness
	t testing.TB
	// kernel is the harness's kernel, which its plugin hands it at Start.
	kernel *kernel.Kernel
	// keyboardMouse and gamepads are input/headless's devices, which it hands the
	// harness as Spawn initializes it, whose changes wait for the next Step.
	keyboardMouse *headless.KeyboardMouse
	gamepads      *headless.Gamepads
	// dragWindow is the window a drag begun by Drag or DragOnto is on in, zero for none.
	dragWindow platform.Window
	// keepingNothing is set by RecordNothing, when no update's interactions are kept and
	// Step asks for no inspection.
	keepingNothing bool
	// deliveredInspections carries each inspection ui delivers to Step, which keeps it
	// in inspections, for Inspections and Rect; only the test's goroutine reads and
	// writes inspections.
	deliveredInspections chan ui.Inspection[ID]
	inspections          []ui.Inspection[ID]
	// mutex guards declare, the function Declare gave last, which the declaring
	// task calls, read, the one readInteractions has the reading task call, and
	// interactions, each update's, which the keeping task adds to.
	mutex        sync.Mutex
	declare      func(tree ui.Tree[ID])
	read         func(interactions ui.Interactions[ID], manager *platform.WindowManager)
	interactions [][]ui.Interaction[ID]
	// expectedReports are the kinds ExpectReport named, and reports every
	// ui.Report the harness checked; only the test's goroutine, which checks what
	// was logged, reads and writes them.
	expectedReports []ui.ReportKind
	reports         []ui.Report
}

// NewHarness answers a harness whose kernel is not yet spawned, quit and checked
// when the test ends, as canvastest's is.
func NewHarness[ID comparable](t testing.TB) *Harness[ID] {
	t.Helper()
	h := &Harness[ID]{
		Harness: canvastest.NewHarness(t),
		t:       t,

		deliveredInspections: make(chan ui.Inspection[ID], 1),
	}
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent]("update", metronome.FixedStep(60)))
	h.ExpectError(h.matchReport)
	return h
}

// Spawn spawns canvastest's plugins with renderConfig and canvasConfig, input,
// input/headless, handing the harness its devices, ui with uiConfig, the harness's
// own plugin, and plugins, in that order, so the
// test's plugins are listed after ui, and their trees lie over the one Declare's
// function declares. It fails the test when the spawn fails.
func (h *Harness[ID]) Spawn(renderConfig *render.Config, canvasConfig *canvas.Config, uiConfig *ui.Config, plugins ...kernel.Plugin) {
	h.t.Helper()
	devices := configuredPlugin{Plugin: headless.NewPlugin(), config: &headless.Config{
		TakeKeyboardMouse: func(keyboardMouse *headless.KeyboardMouse) { h.keyboardMouse = keyboardMouse },
		TakeGamepads:      func(gamepads *headless.Gamepads) { h.gamepads = gamepads },
	}}
	h.Harness.Spawn(renderConfig, canvasConfig, append([]kernel.Plugin{input.NewPlugin(), devices, configuredPlugin{Plugin: ui.NewPlugin[ID](), config: uiConfig}, harnessPlugin[ID]{harness: h}}, plugins...)...)
}

// Declare has the harness's declaring task call declare with its tree on every
// update from the next one, in place of what it called before, so a test declares
// a screen without writing a plugin. A nil declare declares nothing.
func (h *Harness[ID]) Declare(declare func(tree ui.Tree[ID])) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.declare = declare
}

// Step runs one update and draws one frame, as the embedded harness's Step does, the
// frame inspected: it asks ui for an inspection before them, and returns once ui has
// delivered it, for Inspections and Rect. After RecordNothing, it asks for none.
func (h *Harness[ID]) Step() {
	h.t.Helper()
	if h.keepingNothing {
		h.Harness.Step()
		return
	}
	_, requestJob := h.kernel.Publish(inspectionRequestEvent{})
	h.wait("the request for an inspection", requestJob)
	h.Harness.Step()
	select {
	case inspection := <-h.deliveredInspections:
		h.inspections = append(h.inspections, inspection)
	case <-time.After(rendertest.Timeout):
		h.t.Fatalf("uitest: the inspection of the frame stepped was not delivered in %v", rendertest.Timeout)
	}
}

// KeyboardMouse answers input/headless's keyboard and mouse, whose calls queue what the
// player does for the update of the next Step; nil before Spawn.
func (h *Harness[ID]) KeyboardMouse() *headless.KeyboardMouse { return h.keyboardMouse }

// Gamepads answers input/headless's gamepads, none of them connected until the test
// connects one, whose calls queue what the player does for the update of the next Step;
// nil before Spawn.
func (h *Harness[ID]) Gamepads() *headless.Gamepads { return h.gamepads }

// Click has the player move the pointer to the middle of the element with id, press the
// left button there and release it, all in the update of the next Step, which applies it
// to the trees laid out by now. It fails the test at once where something else would get
// the click, or nothing would: before the first Step, with no such element, and where
// its middle is covered, cut away or off the screen. A disabled element gets it, and
// reports nothing.
//
// Several elements with the ID are one target, so where the first is covered by another
// of them, that one is clicked.
func (h *Harness[ID]) Click(id ID) {
	h.t.Helper()
	window, position := h.requirePointerPlace(id)
	h.keyboardMouse.MovePointer(window, position)
	h.keyboardMouse.PressKey(window, input.KeyMouseLeft)
	h.keyboardMouse.ReleaseKey(window, input.KeyMouseLeft)
}

// Hover has the player move the pointer to the middle of the element with id, in the update
// of the next Step. It fails the test at once where Click would. A disabled element takes
// the pointer, and reports nothing.
func (h *Harness[ID]) Hover(id ID) {
	h.t.Helper()
	window, position := h.requirePointerPlace(id)
	h.keyboardMouse.MovePointer(window, position)
}

// Drag has the player move the pointer to the middle of the element with id, press the left
// button there and, holding it, move the pointer by movement, in the window's points, all in
// the update of the next Step. The drag is on until Drop, the pointer moving by
// KeyboardMouse meanwhile. It fails the test at once where Click would.
func (h *Harness[ID]) Drag(id ID, movement platform.Point) {
	h.t.Helper()
	window, position := h.requirePointerPlace(id)
	h.startDrag(window, position, platform.Point{X: position.X + movement.X, Y: position.Y + movement.Y})
}

// DragOnto does what Drag does, moving the pointer to the middle of the element with
// targetID, in the same window, and fails the test where Click of either would.
func (h *Harness[ID]) DragOnto(id, targetID ID) {
	h.t.Helper()
	window, position := h.requirePointerPlace(id)
	targetWindow, targetPosition := h.requirePointerPlace(targetID)
	if targetWindow != window {
		h.t.Fatalf("uitest: the elements with ID %v and %v are in different windows", id, targetID)
	}
	h.startDrag(window, position, targetPosition)
}

// Drop has the player release the left button where the pointer is, in the update of the
// next Step. It fails the test where no Drag or DragOnto came before it.
func (h *Harness[ID]) Drop() {
	h.t.Helper()
	if h.dragWindow == (platform.Window{}) {
		h.t.Fatal("uitest: a drop with nothing dragged")
	}
	h.keyboardMouse.ReleaseKey(h.dragWindow, input.KeyMouseLeft)
	h.dragWindow = platform.Window{}
}

// Type has the player type text into the text field with id, in the update of the next Step:
// characters alone, which press no key, a key such as Enter being pressed by KeyboardMouse. Where
// the field is not edited as the last Step left it, the player clicks it first, which places the
// caret in the text at the field's middle, or behind one that ends before, and the test fails at once
// where Click would.
func (h *Harness[ID]) Type(id ID, text string) {
	h.t.Helper()
	var window platform.Window
	var isEdited bool
	h.readInteractions(func(interactions ui.Interactions[ID], _ *platform.WindowManager) {
		window, _, _ = interactions.(pointerTargets[ID]).FindPointerPlace(id)
		edited, isEditing := interactions.Editing(window)
		isEdited = isEditing && edited == id
	})
	if !isEdited {
		h.Click(id)
	}
	h.keyboardMouse.Type(window, text)
}

// SetFocused gives window the focus, or takes it away, leaving none focused, in the update
// of the next Step: for its keyboard and mouse, whose held keys a loss releases, as for
// platform.
func (h *Harness[ID]) SetFocused(window platform.Window, focused bool) {
	h.t.Helper()
	h.Harness.SetFocused(window, focused)
	h.keyboardMouse.SetFocused(window, focused)
}

// CursorShape answers the shape asked for window's cursor, by ui or by the game, as the last
// Step left it.
func (h *Harness[ID]) CursorShape(window platform.Window) (shape platform.CursorShape) {
	h.t.Helper()
	h.readInteractions(func(_ ui.Interactions[ID], manager *platform.WindowManager) {
		shape, _ = manager.RequestedCursorShape(window)
	})
	return shape
}

// Interactions answers the interactions of every update so far, as the game reacting in
// it read them. After RecordNothing, it answers none.
func (h *Harness[ID]) Interactions() [][]ui.Interaction[ID] {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return slices.Clone(h.interactions)
}

// RecordNothing keeps no update's interactions, has Step ask for no inspection, of ui's or
// of canvas's, and gfx's recording adapter record nothing, as the embedded harness's does,
// for a test that counts what an update and a frame allocate. It is called before Spawn,
// and fails the test after.
func (h *Harness[ID]) RecordNothing() {
	h.t.Helper()
	h.Harness.RecordNothing()
	h.keepingNothing = true
}

// Inspections answers each frame Step drew so far, inspected in ui's terms: its trees,
// their elements with what layout made of them, and the canvas entries each recorded,
// with canvas's inspection of it, which Frames answers too, in Canvas. After
// RecordNothing, it answers none.
func (h *Harness[ID]) Inspections() []ui.Inspection[ID] {
	return slices.Clone(h.inspections)
}

// Rect answers the rectangle of the element with id in the trees last laid out, in
// its screen's units, and whether there is one: the first's where several share the ID,
// trees in their order and a parent before its children. It reads the last Step's
// inspection, or, after RecordNothing, ui.Interactions.
func (h *Harness[ID]) Rect(id ID) (rect m.Rect, found bool) {
	h.t.Helper()
	if !h.keepingNothing {
		return h.findInspectedRect(id)
	}
	h.readInteractions(func(interactions ui.Interactions[ID], _ *platform.WindowManager) {
		rect, found = interactions.Rect(id)
	})
	return rect, found
}

// Focused answers the ID of the element that has window's focus, as the last Step's layout
// left it, and whether one does, as ui.Interactions.Focused does.
func (h *Harness[ID]) Focused(window platform.Window) (id ID, found bool) {
	h.t.Helper()
	h.readInteractions(func(interactions ui.Interactions[ID], _ *platform.WindowManager) {
		id, found = interactions.Focused(window)
	})
	return id, found
}

// Editing answers the ID of the text field edited in window, as the last Step left it, and
// whether one is, as ui.Interactions.Editing does.
func (h *Harness[ID]) Editing(window platform.Window) (id ID, found bool) {
	h.t.Helper()
	h.readInteractions(func(interactions ui.Interactions[ID], _ *platform.WindowManager) {
		id, found = interactions.Editing(window)
	})
	return id, found
}

// ExpectReport names a kind of report the test expects: a ui.Report of it that the
// kernel logs fails no test. A ui report of a kind no call named fails it.
func (h *Harness[ID]) ExpectReport(kind ui.ReportKind) {
	h.expectedReports = append(h.expectedReports, kind)
}

// Reports answers every ui.Report the harness has checked so far, expected or not,
// in the order logged: each Step checks what was logged during it.
func (h *Harness[ID]) Reports() []ui.Report {
	return slices.Clone(h.reports)
}

// startDrag has the player press the left button at position of window and move to end.
func (h *Harness[ID]) startDrag(window platform.Window, position, end platform.Point) {
	h.keyboardMouse.MovePointer(window, position)
	h.keyboardMouse.PressKey(window, input.KeyMouseLeft)
	h.keyboardMouse.MovePointer(window, end)
	h.dragWindow = window
}

// findInspectedRect answers what Rect does, from the last Step's inspection.
func (h *Harness[ID]) findInspectedRect(id ID) (rect m.Rect, found bool) {
	if len(h.inspections) == 0 {
		return m.Rect{}, false
	}
	for _, tree := range h.inspections[len(h.inspections)-1].Trees {
		for index := range tree.Elements {
			element := &tree.Elements[index]
			if elementID, hasID := element.ID.Get(); hasID && elementID == id && element.Active {
				return element.Box, true
			}
		}
	}
	return m.Rect{}, false
}

// requirePointerPlace answers the window and the point of it a pointer is at in the
// middle of the element with id, failing the test where it would not be on that.
func (h *Harness[ID]) requirePointerPlace(id ID) (platform.Window, platform.Point) {
	h.t.Helper()
	window, position, err := h.findPointerPlace(id)
	if err != nil {
		h.t.Fatalf("uitest: %v", err)
	}
	return window, position
}

// findPointerPlace answers what requirePointerPlace does, and an error where a pointer
// there would not be on the element with id.
func (h *Harness[ID]) findPointerPlace(id ID) (window platform.Window, position platform.Point, err error) {
	h.t.Helper()
	h.readInteractions(func(interactions ui.Interactions[ID], _ *platform.WindowManager) {
		if _, found := interactions.Rect(id); !found {
			err = fmt.Errorf("no element with ID %v has been laid out", id)
			return
		}
		targets := interactions.(pointerTargets[ID])
		var takesPointer bool
		window, position, takesPointer = targets.FindPointerPlace(id)
		if !takesPointer {
			err = fmt.Errorf("the element with ID %v takes no pointer, as it is drawn into a texture or not at all", id)
			return
		}
		target, isTaken := targets.FindTarget(window, position)
		targetID, hasID := target.ID.Get()
		switch {
		case !isTaken:
			err = fmt.Errorf("nothing takes the pointer at the middle of the element with ID %v, %v: it is cut away, off the screen or ignores hit tests there", id, position)
		case !hasID:
			err = fmt.Errorf("an element with no ID takes the pointer at the middle of the element with ID %v, %v", id, position)
		case targetID != id:
			err = fmt.Errorf("the element with ID %v takes the pointer at the middle of the one with ID %v, %v", targetID, id, position)
		case target.Part != ui.PartNone:
			err = fmt.Errorf("a scrollbar of the element with ID %v takes the pointer at its middle, %v", id, position)
		}
	})
	return window, position, err
}

// readInteractions has the harness's reading task call read with Interactions and the
// windows between two beats, and returns once it has.
func (h *Harness[ID]) readInteractions(read func(interactions ui.Interactions[ID], manager *platform.WindowManager)) {
	h.t.Helper()
	h.mutex.Lock()
	h.read = read
	h.mutex.Unlock()
	_, readJob := h.kernel.Publish(readEvent{})
	h.wait("reading the interactions", readJob)
}

// wait returns once job has ended, and fails the test where what it does takes too long.
func (h *Harness[ID]) wait(what string, job kernel.JobHandle) {
	h.t.Helper()
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, job)
	select {
	case <-signal.C():
	case <-time.After(rendertest.Timeout):
		h.t.Fatalf("uitest: %s did not finish in %v", what, rendertest.Timeout)
	}
}

// matchReport is a match the embedded harness checks a logged error with: it keeps each ui.Report, and answers true of one of a kind
// ExpectReport named.
func (h *Harness[ID]) matchReport(logged error) bool {
	report, isReport := errors.AsType[ui.Report](logged)
	if !isReport {
		return false
	}
	h.reports = append(h.reports, report)
	return slices.Contains(h.expectedReports, report.Kind)
}

// pointerTargets is what the value of ui.Interactions answers beside it, for the harness
// to tell who gets a pointer.
type pointerTargets[ID comparable] interface {
	FindPointerPlace(id ID) (platform.Window, platform.Point, bool)
	FindTarget(window platform.Window, point platform.Point) (engine.Target[ID], bool)
}
