package platformtest

import (
	"errors"
	"fmt"
	"os"
	"runtime"
	"slices"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/platform"
)

// pumpEvent runs the harness's edit under the WindowManager's write lock,
// then ProcessEvents and ProcessInput.
type pumpEvent struct{}

// useKeyboardEvent runs the harness's useKeyboard under platform's
// OnScreenKeyboard's write lock.
type useKeyboardEvent struct{}

// harness spawns a kernel of platform, input, the driver's plugin and itself
// from the main thread, edits its WindowManager and pumps, uses platform's
// on-screen keyboard, records the window events platform publishes, and
// apart from them input's, calls the driver, and quits the kernel, failing
// the test on every error logged.
type harness struct {
	t      *testing.T
	driver Driver
	// pluginName is the name of the plugin the driver last answered.
	pluginName kernel.PluginName
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	edit       func(manager *platform.WindowManager)
	// useKeyboard is what useKeyboardEvent runs.
	useKeyboard func(keyboard platform.WriteOnScreenKeyboard)
	mutex       sync.Mutex
	logged      []error
	// published is every window opened, closed and asked to close, and
	// changed every focus, resize, monitor's metrics and safe area, in the
	// order platform published them; inputPublished is input's events.
	published      []any
	changed        []any
	inputPublished []any
	quitted        bool
}

func newHarness(t *testing.T, driver Driver) *harness {
	t.Helper()
	h := &harness{t: t, driver: driver}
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

// spawn spawns the kernel with the driver's plugin and its config, opening
// mainWindow at start unless it is nil, and fails the test on Spawn's error.
// It skips the test on Linux with no display.
func (h *harness) spawn(mainWindow *platform.WindowEntry) {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	var err error
	RunOnMainThread(func() {
		plugin, config := h.driver.Plugin(mainWindow)
		h.pluginName = plugin.Name()
		var id kernel.KernelID
		id, err = h.supervisor.Spawn(map[kernel.PluginName]any{h.pluginName: config}, 2, platform.NewPlugin(), input.NewPlugin(), plugin, h)
		h.kernel = h.supervisor.GetKernel(id)
	})
	if err != nil {
		h.t.Fatal(err)
	}
}

// call runs call, a call of the driver's, on the main thread, skipping the
// test when it answers an error of Unsupported's, and failing it on another.
func (h *harness) call(call func() error) {
	h.t.Helper()
	var err error
	RunOnMainThread(func() { err = call() })
	var unsupportedErr *unsupported
	switch {
	case errors.As(err, &unsupportedErr):
		h.t.Skipf("the driver cannot do what the test needs: %s", unsupportedErr.reason)
	case err != nil:
		h.t.Fatalf("the driver failed: %v", err)
	}
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents and ProcessInput, ticking the main thread until they
// have run.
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
	RunOnMainThread(func() {
		_, out := h.kernel.Publish(event)
		signal := kernel.NewSignal()
		h.kernel.Notify(signal, out)
		finished = h.tickUntil(signal.C())
	})
	if !finished {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// openWindow opens entry and pumps, and pumps again, for what the system
// sends a window as it opens, as Wayland's keyboard sends its keymap. It
// fails the test unless the window opened, and answers it, with what the
// pumps published taken, input's events with the window's, so that a test
// starts from no input published.
func (h *harness) openWindow(entry platform.WindowEntry) platform.Window {
	h.t.Helper()
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(entry) })
	h.pump(nil)
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowOpenedEvent{Window: window}}) {
		h.t.Fatalf("opening published %v, want the window opened", published)
	}
	h.takeInput()
	return window
}

// takePublished answers the windows opened, closed and asked to close since
// its last call.
func (h *harness) takePublished() []any { return h.take(&h.published) }

// takeChanged answers the focus, resize, monitor and safe area events
// published since its last call.
func (h *harness) takeChanged() []any { return h.take(&h.changed) }

// takeInput answers input's events published since its last call.
func (h *harness) takeInput() []any { return h.take(&h.inputPublished) }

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

// useOnScreenKeyboard runs use over platform's on-screen keyboard under its
// write lock, ticking the main thread until it has run.
func (h *harness) useOnScreenKeyboard(use func(keyboard platform.WriteOnScreenKeyboard)) {
	h.t.Helper()
	h.useKeyboard = use
	publishAndWait(h, useKeyboardEvent{})
}

// takeLogged answers the errors logged since its last call, which then fail
// the test no more.
func (h *harness) takeLogged() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	logged := h.logged
	h.logged = nil
	return logged
}

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	finished := false
	RunOnMainThread(func() {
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

func (*harness) Name() kernel.PluginName { return "platformtest" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	platformTasks, _ := c.Resource[platform.Tasks]()
	inputTasks, _ := c.Resource[input.Tasks]()
	edit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		pump := ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited.Handle())
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	useKeyboard := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
		h.useKeyboard(platform.ElevateOnScreenKeyboard(keyboard))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useKeyboardEvent) (useKeyboardEvent, kernel.JobHandle) {
		return event, ex.Schedule(useKeyboard, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h, &h.published)
	subscribeRecord[platform.WindowClosedEvent](c, h, &h.published)
	subscribeRecord[platform.CloseRequestedEvent](c, h, &h.published)
	subscribeRecord[platform.FocusEvent](c, h, &h.changed)
	subscribeRecord[platform.ResizeEvent](c, h, &h.changed)
	subscribeRecord[platform.MonitorMetricsEvent](c, h, &h.changed)
	subscribeRecord[platform.SafeAreaEvent](c, h, &h.changed)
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
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("platformtest %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}

// shownWindow is testWindow shown, for the tests that need the focus or the
// pointer.
var shownWindow = func() platform.WindowEntry {
	shown := testWindow
	shown.Hidden = false
	return shown
}()
