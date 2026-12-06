//go:build (windows || linux || darwin) && (amd64 || arm64)

package sdl3_test

import (
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/platform/platformtest"
	"github.com/dvoyni/cog/plugins/sdl3"
	redist "github.com/dvoyni/cog/redist/sdl3"
)

// TestMain keeps the main thread for platformtest's suite and this
// package's own tests: SDL is started, called and stopped there.
func TestMain(m *testing.M) { platformtest.RunMain(m) }

// pumpEvent runs the harness's edit under the WindowManager's write lock and
// its editFields under EditedTextFields', then ProcessEvents and
// ProcessInput.
type pumpEvent struct{}

// readStateEvent runs the harness's readState under input's State's read
// lock.
type readStateEvent struct{}

// harness spawns a kernel of platform, input, sdl3 and itself from the main
// thread, edits its WindowManager and input's EditedTextFields and pumps,
// reads input's State, records the windows platform opens, closes and is
// asked to close, and apart from them input's events, and quits it, failing
// the test on every error logged. platformtest's suite has a harness of its
// own for the tests it holds.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	plugin     *sdl3.Plugin
	edit       func(manager *platform.WindowManager)
	editFields func(fields input.WriteEditedTextFields)
	readState  func(state *input.State)
	// inputSkipped has pump run no ProcessInput.
	inputSkipped bool
	mutex        sync.Mutex
	logged       []error
	// published is every window opened, closed and asked to close, in the
	// order platform published them; inputPublished is input's events, which
	// takeInput takes.
	published      []any
	inputPublished []any
	quitted        bool
}

func newHarness(t *testing.T) *harness {
	t.Helper()
	h := &harness{t: t}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(func() {
		if !h.quitted && !h.quit() {
			t.Error("the kernel did not quit in 5s")
		}
		h.mutex.Lock()
		defer h.mutex.Unlock()
		for _, err := range h.logged {
			t.Errorf("logged %v", err)
		}
	})
	return h
}

// spawn spawns the kernel, sdl3 opening no main window, and fails the test
// on Spawn's error. It skips the test on Linux with no display.
func (h *harness) spawn() {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	var err error
	platformtest.RunOnMainThread(func() {
		var id kernel.KernelID
		h.plugin = sdl3.NewPlugin()
		id, err = h.supervisor.Spawn(nil, 2, platform.NewPlugin(), input.NewPlugin(), h.plugin, h)
		h.kernel = h.supervisor.GetKernel(id)
	})
	if err != nil {
		h.t.Fatal(err)
	}
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents and ProcessInput, unless inputSkipped, ticking the main
// thread until they have run.
func (h *harness) pump(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	publishAndWait(h, pumpEvent{})
}

// publishAndWait publishes event, ticking the main thread until its jobs have
// run.
func publishAndWait[E any](h *harness, event E) {
	h.t.Helper()
	finished := false
	platformtest.RunOnMainThread(func() {
		_, out := h.kernel.Publish(event)
		signal := kernel.NewSignal()
		h.kernel.Notify(signal, out)
		finished = h.tickUntil(signal.C())
	})
	if !finished {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// openWindow opens entry and pumps, then pushes SDL's keymap change and
// pumps, as SDL sends one once a window opens on Wayland, whose keyboard
// delivers its keymap then. It fails the test unless the window opened, and
// answers it, with what the pumps published taken, input's events with the
// window's, so that a test starts from no input published.
func (h *harness) openWindow(entry platform.WindowEntry) platform.Window {
	h.t.Helper()
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(entry) })
	h.pushed(sdl3.PushKeymapChanged)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowOpenedEvent{Window: window}}) {
		h.t.Fatalf("opening published %v, want the window opened", published)
	}
	h.takeInput()
	return window
}

// takePublished answers the windows opened, closed and asked to close since
// its last call.
func (h *harness) takePublished() []any { return h.take(&h.published) }

// take answers what recorded holds, emptying it.
func (h *harness) take(recorded *[]any) []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	taken := *recorded
	*recorded = nil
	return taken
}

// pumpUntil pumps until done, which reads the WindowManager before each
// pump, answers true, and answers false when that takes over 5s.
func (h *harness) pumpUntil(done func(manager *platform.WindowManager) bool) bool {
	h.t.Helper()
	finished := false
	for deadline := time.Now().Add(5 * time.Second); !finished && time.Now().Before(deadline); {
		h.pump(func(manager *platform.WindowManager) { finished = done(manager) })
	}
	return finished
}

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	finished := false
	platformtest.RunOnMainThread(func() {
		h.supervisor.Quit()
		finished = h.tickUntil(h.supervisor.Done())
	})
	return finished
}

// tickUntil ticks the main thread until done is closed, and answers false
// when that takes over 5s.
func (h *harness) tickUntil(done <-chan struct{}) bool {
	deadline := time.Now().Add(5 * time.Second)
	for time.Now().Before(deadline) {
		h.supervisor.TickMainThread()
		select {
		case <-done:
			return true
		case <-time.After(time.Millisecond):
		}
	}
	return false
}

// subscribeRecord records every E published in recorded, under h's mutex.
func subscribeRecord[E any](c *kernel.Configurator, h *harness, recorded *[]any) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		*recorded = append(*recorded, event)
		h.mutex.Unlock()
		return event, in
	})
}

func (*harness) Name() kernel.PluginName { return "harness" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	edit := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager], fields kernel.Write[input.EditedTextFields]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get())
		}
		if h.editFields != nil {
			h.editFields(input.ElevateEditedTextFields(fields))
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited.Handle())
		if h.inputSkipped {
			return event, pump.Handle()
		}
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	readState := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, state kernel.Read[*input.State]) kernel.NoResult {
		h.readState(state.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readStateEvent) (readStateEvent, kernel.JobHandle) {
		return event, ex.Schedule(readState, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h, &h.published)
	subscribeRecord[platform.WindowClosedEvent](c, h, &h.published)
	subscribeRecord[platform.CloseRequestedEvent](c, h, &h.published)
	subscribeRecord[input.KeyEvent](c, h, &h.inputPublished)
	subscribeRecord[input.TextEvent](c, h, &h.inputPublished)
	subscribeRecord[input.LayoutChangedEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerEnterEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerMoveEvent](c, h, &h.inputPublished)
	subscribeRecord[input.PointerLeaveEvent](c, h, &h.inputPublished)
	subscribeRecord[input.ScrollEvent](c, h, &h.inputPublished)
	return nil
}

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(source kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

// testWindow is the window the tests open: hidden, so that none takes the
// screen.
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("sdl3 test %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}

// shownWindow is testWindow shown, for the tests that need the focus or the
// pointer.
var shownWindow = func() platform.WindowEntry {
	shown := testWindow
	shown.Hidden = false
	return shown
}()

func TestALibraryDirHoldingNoSDLFailsTheSpawnNamingTheFile(t *testing.T) {
	directory := t.TempDir()
	path := filepath.Join(directory, filepath.FromSlash(redist.File))
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	supervisor := kernel.NewSupervisor(nil)
	t.Cleanup(supervisor.Quit)
	config := &sdl3.Config{LibraryDir: directory}
	_, err := supervisor.Spawn(map[kernel.PluginName]any{sdl3.PluginName: config}, 1, platform.NewPlugin(), sdl3.NewPlugin())
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("Spawn answered %v, want an error naming %s", err, path)
	}
}

// TestAnOpenedWindowsNativeWindowIsACAMetalLayerOnMacOS checks the native
// window sdl3 names on macOS, the CAMetalLayer of the Metal view it makes in
// the window, which gfx makes its surface from.
func TestAnOpenedWindowsNativeWindowIsACAMetalLayerOnMacOS(t *testing.T) {
	if runtime.GOOS != "darwin" {
		t.Skip("only macOS has a CAMetalLayer")
	}
	h := newHarness(t)
	h.spawn()
	window := h.openWindow(testWindow)

	var native platform.NativeHandle
	h.pump(func(manager *platform.WindowManager) { native = manager.Native(window) })

	var metalLayer bool
	platformtest.RunOnMainThread(func() { metalLayer = isMetalLayer(native.Window) })
	if !metalLayer {
		t.Errorf("the opened window's native window %#x is no CAMetalLayer", native.Window)
	}
}
