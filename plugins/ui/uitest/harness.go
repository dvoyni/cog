package uitest

import (
	"errors"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/canvas/canvastest"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/input/headless"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
	"github.com/dvoyni/cog/plugins/ui"
)

// Harness runs ui in a real kernel on render's fake GPU, for ui's tests and those
// of the games that use it. It is canvastest's harness, whose calls it keeps, with
// an update track, input with a fake keyboard, mouse and gamepads, and ui spawned
// after canvas, a declaring task of its own after ui, and ui's reports expected by
// kind. ID is the game's own type of element IDs.
//
// Step runs one update, which pumps platform's events and processes input before
// ui's own handler of it, and then draws one frame, inspected in canvas's terms. A
// second update track panics as it is spawned.
//
// It is strict, as canvastest's is: the test fails on every error the kernel
// logged, unless it is a ui.Report of a kind the test named with ExpectReport, a
// canvas.Report of a kind named with the embedded harness's ExpectReport, or an
// error a match given ExpectError answers true of.
//
// It runs on gfx's recording adapter alone: on the software adapter gogpu binds the
// keyboard and mouse the harness binds.
type Harness[ID comparable] struct {
	*canvastest.Harness
	t testing.TB
	// kernel is the harness's kernel, which its plugin hands it at Start.
	kernel *kernel.Kernel
	// keyboardMouse and gamepads are the fake devices, whose changes wait for the
	// next Step.
	keyboardMouse *headless.KeyboardMouse
	gamepads      *headless.Gamepads
	// mutex guards declare, the function Declare gave last, which the declaring
	// task calls, and read, the one readInteractions has the reading task call.
	mutex   sync.Mutex
	declare func(tree ui.Tree[ID])
	read    func(interactions ui.Interactions[ID])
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
		Harness:       canvastest.NewHarness(t),
		t:             t,
		keyboardMouse: headless.NewKeyboardMouse(),
		gamepads:      headless.NewGamepads(),
	}
	h.AddTrack(metronome.NewTrack[metronome.UpdateEvent](metronome.FixedStep(60)))
	h.ExpectError(h.matchReport)
	return h
}

// Spawn spawns canvastest's plugins with renderConfig and canvasConfig, input, ui
// with uiConfig, the harness's own plugin, and plugins, in that order, so the
// test's plugins are listed after ui, and their trees lie over the one Declare's
// function declares. It fails the test when the spawn fails.
func (h *Harness[ID]) Spawn(renderConfig *render.Config, canvasConfig *canvas.Config, uiConfig *ui.Config, plugins ...kernel.Plugin) {
	h.t.Helper()
	h.Harness.Spawn(renderConfig, canvasConfig, append([]kernel.Plugin{input.NewPlugin(), configuredPlugin[ID]{Plugin: ui.NewPlugin[ID](), config: uiConfig}, harnessPlugin[ID]{harness: h}}, plugins...)...)
}

// Declare has the harness's declaring task call declare with its tree on every
// update from the next one, in place of what it called before, so a test declares
// a screen without writing a plugin. A nil declare declares nothing.
func (h *Harness[ID]) Declare(declare func(tree ui.Tree[ID])) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.declare = declare
}

// Rect answers the rectangle of the element with id in the trees last laid out, in
// its screen's units, and whether there is one, as ui.Interactions.Rect does.
func (h *Harness[ID]) Rect(id ID) (rect m.Rect, found bool) {
	h.t.Helper()
	h.readInteractions(func(interactions ui.Interactions[ID]) {
		rect, found = interactions.Rect(id)
	})
	return rect, found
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

// readInteractions has the harness's reading task call read with Interactions
// between two beats, and returns once it has.
func (h *Harness[ID]) readInteractions(read func(interactions ui.Interactions[ID])) {
	h.t.Helper()
	h.mutex.Lock()
	h.read = read
	h.mutex.Unlock()
	_, readJob := h.kernel.Publish(readEvent{})
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, readJob)
	select {
	case <-signal.C():
	case <-time.After(rendertest.Timeout):
		h.t.Fatalf("uitest: reading the interactions did not finish in %v", rendertest.Timeout)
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
