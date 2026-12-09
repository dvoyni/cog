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

// pumpEvent runs the harness's edit under the WindowManager's write lock and
// its editFields under input's EditedTextFields', then ProcessEvents and
// ProcessInput, unless inputSkipped.
type pumpEvent struct{}

// readStateEvent runs the harness's readState under input's State's read
// lock.
type readStateEvent struct{}

// useKeyboardEvent runs the harness's useKeyboard under platform's
// OnScreenKeyboard's write lock.
type useKeyboardEvent struct{}

// readOperatingSystemEvent records what platform's OperatingSystem answers
// in the harness's operatingSystem, under its read lock.
type readOperatingSystemEvent struct{}

// answeredOperatingSystem is the operating system as platform's
// OperatingSystem answers it.
type answeredOperatingSystem struct {
	name, version, deviceModel, deviceManufacturer string
}

// harness spawns a kernel of platform, input, the driver's plugin and itself
// from the main thread, edits its WindowManager and input's
// EditedTextFields and pumps, reads input's State, uses platform's on-screen
// keyboard, reads platform's OperatingSystem, records the window events
// platform publishes, and apart from
// them input's, calls the driver, and quits the kernel, failing the test on
// every error logged.
type harness struct {
	t      testing.TB
	driver Driver
	// pluginName is the name of the plugin the driver last answered.
	pluginName kernel.PluginName
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	edit       func(manager *platform.WindowManager)
	editFields func(fields input.WriteEditedTextFields)
	readState  func(state *input.State)
	// inputSkipped has pump run no ProcessInput.
	inputSkipped bool
	// useKeyboard is what useKeyboardEvent runs.
	useKeyboard func(keyboard platform.WriteOnScreenKeyboard)
	// operatingSystem is what platform's OperatingSystem answered at the
	// last readOperatingSystemEvent.
	operatingSystem answeredOperatingSystem
	// finished is the signal a publication waits for its jobs by, made
	// once, so that waiting allocates nothing.
	finished *kernel.Signal
	mutex    sync.Mutex
	logged   []error
	// published is every window opened, closed and asked to close, and
	// changed every focus, resize, monitor's metrics and safe area, in the
	// order platform published them; inputPublished is input's events.
	published      []any
	changed        []any
	inputPublished []any
	// counting has the recorders count input's events in inputCounted,
	// and record none, so that an allocation gate counts none of their
	// allocations.
	counting     bool
	inputCounted int
	quitted      bool
}

func newHarness(t testing.TB, driver Driver) *harness {
	t.Helper()
	h := &harness{t: t, driver: driver, finished: kernel.NewSignal()}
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
	h.spawnConfigured(mainWindow, platform.Config{})
}

// spawnConfigured spawns as spawn does, platform configured with
// platformConfig.
func (h *harness) spawnConfigured(mainWindow *platform.WindowEntry, platformConfig platform.Config) {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	var err error
	RunOnMainThread(func() {
		plugin, config := h.driver.Plugin(mainWindow)
		h.pluginName = plugin.Name()
		var id kernel.KernelID
		configs := map[kernel.PluginName]any{h.pluginName: config, platform.PluginName: &platformConfig}
		id, err = h.supervisor.Spawn(configs, 2, platform.NewPlugin(), input.NewPlugin(), plugin, h)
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
	h.check(err)
}

// check skips the test when err is an error of Unsupported's, and fails it
// on another.
func (h *harness) check(err error) {
	h.t.Helper()
	var unsupportedErr *unsupported
	switch {
	case errors.As(err, &unsupportedErr):
		h.t.Skipf("the driver cannot do what the test needs: %s", unsupportedErr.reason)
	case err != nil:
		h.t.Fatalf("the driver failed: %v", err)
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

// pumpHere pumps as pump does with no edit, from the main thread, which it
// runs on, allocating nothing, and answers false when the pump took over 5s.
func (h *harness) pumpHere() bool {
	h.edit = nil
	return publishHere(h, pumpEvent{})
}

// editTextFields runs edit over input's EditedTextFields under its write
// lock, then pumps, so that ProcessInput tells the plugin what changed.
func (h *harness) editTextFields(edit func(fields input.WriteEditedTextFields)) {
	h.t.Helper()
	h.editFields = edit
	defer func() { h.editFields = nil }()
	h.pump(nil)
}

// readInputState runs read over input's State under its read lock, ticking
// the main thread until it has run.
func (h *harness) readInputState(read func(state *input.State)) {
	h.t.Helper()
	h.readState = read
	publishAndWait(h, readStateEvent{})
}

// label answers input's State's label of key.
func (h *harness) label(key input.Key) rune {
	h.t.Helper()
	var label rune
	h.readInputState(func(state *input.State) { label = state.Label(key) })
	return label
}

// publishAndWait publishes event, ticking the main thread until its jobs have
// run.
func publishAndWait[E any](h *harness, event E) {
	h.t.Helper()
	finished := false
	RunOnMainThread(func() { finished = publishHere(h, event) })
	if !finished {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// publishHere publishes event from the main thread, which it runs on,
// ticking it until event's jobs have run, allocating nothing, and answers
// false when that took over 5s.
func publishHere[E any](h *harness, event E) bool {
	_, out := h.kernel.Publish(event)
	h.kernel.Notify(h.finished, out)
	return h.tickUntil(h.finished.C())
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

// readOperatingSystem answers what platform's OperatingSystem answers, read
// under its read lock, ticking the main thread until it has run.
func (h *harness) readOperatingSystem() answeredOperatingSystem {
	h.t.Helper()
	publishAndWait(h, readOperatingSystemEvent{})
	return h.operatingSystem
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

// readCounted answers how many events of input's the recorders counted so
// far.
func (h *harness) readCounted() int {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	return h.inputCounted
}

// quit terminates the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	finished := false
	RunOnMainThread(func() {
		h.supervisor.Terminate()
		finished = h.tickUntil(h.supervisor.Done())
	})
	return finished
}

// tickUntil ticks the main thread until done delivers, yielding between
// ticks, allocating nothing, and answers false when that takes over 5s.
func (h *harness) tickUntil(done <-chan struct{}) bool {
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); runtime.Gosched() {
		h.supervisor.TickMainThread()
		select {
		case <-done:
			return true
		default:
		}
	}
	return false
}

// subscribeRecord records every E published in recorded, under h's mutex,
// or while h is counting adds it to counted, unless nil, recording none.
func subscribeRecord[E any](c *kernel.Configurator, h *harness, recorded *[]any, counted *int) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		switch {
		case !h.counting:
			*recorded = append(*recorded, event)
		case counted != nil:
			*counted++
		}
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
	useKeyboard := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
		h.useKeyboard(platform.ElevateOnScreenKeyboard(keyboard))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useKeyboardEvent) (useKeyboardEvent, kernel.JobHandle) {
		return event, ex.Schedule(useKeyboard, kernel.NoArg{}, in).Handle()
	})
	readOperatingSystem := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, system kernel.Read[platform.OperatingSystem]) kernel.NoResult {
		answered := system.Get()
		h.operatingSystem = answeredOperatingSystem{answered.Name(), answered.Version(), answered.DeviceModel(), answered.DeviceManufacturer()}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readOperatingSystemEvent) (readOperatingSystemEvent, kernel.JobHandle) {
		return event, ex.Schedule(readOperatingSystem, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h, &h.published, nil)
	subscribeRecord[platform.WindowClosedEvent](c, h, &h.published, nil)
	subscribeRecord[platform.CloseRequestedEvent](c, h, &h.published, nil)
	subscribeRecord[platform.FocusEvent](c, h, &h.changed, nil)
	subscribeRecord[platform.ResizeEvent](c, h, &h.changed, nil)
	subscribeRecord[platform.MonitorMetricsEvent](c, h, &h.changed, nil)
	subscribeRecord[platform.SafeAreaEvent](c, h, &h.changed, nil)
	subscribeRecord[input.KeyEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.TextEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.LayoutChangedEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.PointerEnterEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.PointerMoveEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.PointerLeaveEvent](c, h, &h.inputPublished, &h.inputCounted)
	subscribeRecord[input.ScrollEvent](c, h, &h.inputPublished, &h.inputCounted)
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
