package platform_test

import (
	"fmt"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/platform"
)

// fake is the implementing plugin: it installs itself as Windows, an in-memory
// writable filesystem, an in-memory value store and its read mounts. It opens each window at once, reporting it open from the
// next Pump, and records every call platform makes.
type fake struct {
	installWindows  bool
	installWritable bool
	calls           []string
	writable        *memoryFileSystem
	mounts          []platform.ReadMountSocket
	// windowChanges are what the next Pump reports.
	windowChanges []platform.WindowChange
	nextNative    uintptr
	// cursorModes is every window's effective cursor mode, which SetCursor
	// sets to the requested one, but CursorModeNormal for lackedCursorMode.
	cursorModes      map[platform.Window]platform.CursorMode
	lackedCursorMode platform.CursorMode
	// cursorPositionError is what SetCursorPosition answers.
	cursorPositionError error
	// dropOpenings, while set, keeps Pump from reporting the windows Open
	// opens, so the window state knows them without their being open.
	dropOpenings bool
	// monitors is what MonitorMetrics answers for each window, and unknown
	// for a window missing.
	monitors map[platform.Window]platform.MonitorMetrics
	// deviceSleep, where set, is bound to DeviceSleepSocket.
	deviceSleep *recordingDeviceSleep
}

func newFake() *fake {
	return &fake{
		installWindows:  true,
		installWritable: true,
		writable:        &memoryFileSystem{MapFS: fstest.MapFS{}},
		cursorModes:     map[platform.Window]platform.CursorMode{},
		monitors:        map[platform.Window]platform.MonitorMetrics{},
	}
}

func (*fake) Name() kernel.PluginName { return "fake" }

func (*fake) Dependencies() []kernel.PluginName { return nil }

func (f *fake) Init(c *kernel.Configurator, config any) error {
	if f.installWindows {
		c.BindSocket(kernel.Fill[platform.WindowsSocket](f))
	}
	if f.installWritable {
		c.BindSocket(kernel.Fill[platform.WriteFSSocket](f.writable))
	}
	for _, mount := range f.mounts {
		c.AttachSocket(mount)
	}
	if f.deviceSleep != nil {
		c.BindSocket(kernel.Fill[platform.DeviceSleepSocket](f.deviceSleep))
	}
	return nil
}

func (*fake) Start(*kernel.Kernel) error { return nil }

func (*fake) Stop(*kernel.Kernel) error { return nil }

func (*fake) Destroy() error { return nil }

func (f *fake) Open(window platform.Window, entry platform.WindowEntry) error {
	f.calls = append(f.calls, "open "+entry.Title)
	f.nextNative++
	if f.dropOpenings {
		return nil
	}
	f.windowChanges = append(f.windowChanges, platform.WindowChange{
		Kind:            platform.WindowChangeOpened,
		Window:          window,
		Size:            entry.Size,
		FramebufferSize: platform.Size{Width: entry.Size.Width * 2, Height: entry.Size.Height * 2},
		Scale:           2,
		Native:          platform.NativeHandle{System: platform.WindowSystemX11, Display: 1, Window: f.nextNative},
	})
	return nil
}

func (f *fake) Change(window platform.Window, previous, next platform.WindowEntry) error {
	f.calls = append(f.calls, fmt.Sprintf("change %v to %v", previous, next))
	return nil
}

func (f *fake) SetCursor(window platform.Window, cursor platform.CursorRequest) error {
	f.calls = append(f.calls, fmt.Sprintf("cursor %v", cursor))
	f.cursorModes[window] = cursor.Mode
	if cursor.Mode == f.lackedCursorMode {
		f.cursorModes[window] = platform.CursorModeNormal
	}
	return nil
}

func (f *fake) EffectiveCursorMode(window platform.Window) platform.CursorMode {
	return f.cursorModes[window]
}

func (f *fake) MonitorMetrics(window platform.Window) (platform.MonitorMetrics, bool) {
	metrics, known := f.monitors[window]
	return metrics, known
}

func (f *fake) SetCursorPosition(window platform.Window, position platform.Point) error {
	f.calls = append(f.calls, fmt.Sprintf("cursor position %v", position))
	return f.cursorPositionError
}

func (f *fake) Close(window platform.Window) error {
	f.calls = append(f.calls, "close")
	return nil
}

func (f *fake) ReleaseNativeHandle(window platform.Window) {
	f.calls = append(f.calls, "release native handle")
}

func (f *fake) Pump(changes []platform.WindowChange) []platform.WindowChange {
	changes = append(changes, f.windowChanges...)
	f.windowChanges = f.windowChanges[:0]
	return changes
}

// recordingDeviceSleep is the device sleep seam as the fake binds it: it
// records whether each call allowed the device's sleep.
type recordingDeviceSleep struct {
	calls []bool
}

func (d *recordingDeviceSleep) SetDeviceSleepAllowed(allowed bool) {
	d.calls = append(d.calls, allowed)
}

// pumpEvent asks the test plugin to schedule ProcessEvents.
type pumpEvent struct{}

// editEvent asks it to run the harness's edit under the manager's write lock.
type editEvent struct{}

// readEvent asks it to run the harness's read under the files' and values'
// read locks.
type readEvent struct{}

// writeEvent asks it to run the harness's write under their write locks.
type writeEvent struct{}

// useKeyboardEvent asks it to run the harness's useKeyboard under the
// on-screen keyboard's write lock.
type useKeyboardEvent struct{}

// readKeyboardEvent asks it to run the harness's readKeyboard under the
// on-screen keyboard's read lock.
type readKeyboardEvent struct{}

// openURLEvent asks it to run the harness's openURL under the URLOpener's
// read lock.
type openURLEvent struct{}

// readOperatingSystemEvent asks it to record what the OperatingSystem
// answers in the harness's operatingSystem, under its read lock.
type readOperatingSystemEvent struct{}

// harness is a kernel of the fake, platform and a test plugin, which
// schedules ProcessEvents and request edits on demand and records every
// window event platform publishes.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	fake       *fake
	manager    *platform.WindowManager
	edit       func(manager *platform.WindowManager)
	read       func(filesystem platform.FS, values *platform.Values)
	write      func(filesystem platform.WriteFS, values *platform.Values)
	// useKeyboard and readKeyboard are what useKeyboardEvent and
	// readKeyboardEvent run.
	useKeyboard  func(keyboard platform.WriteOnScreenKeyboard)
	readKeyboard func(keyboard platform.OnScreenKeyboard)
	openURL      func(opener platform.URLOpener)
	// operatingSystem is what the OperatingSystem answered at the last
	// readOperatingSystemEvent.
	operatingSystem fixedOperatingSystem
	mutex           sync.Mutex
	published       []any
	errors          []error
	// cancelCloses has the harness's own handler, after its recorders, set
	// every close request's Cancel.
	cancelCloses bool
}

func (h *harness) Name() kernel.PluginName { return "test" }

func (*harness) Dependencies() []kernel.PluginName { return []kernel.PluginName{platform.PluginName} }

func (h *harness) Init(c *kernel.Configurator, config any) error {
	tasks, _ := c.Resource[platform.Tasks]()
	h.manager, _ = c.Resource[*platform.WindowManager]()
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(tasks.ProcessEvents, kernel.NoArg{}).Handle())
	})
	edit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		h.edit(manager.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event editEvent) (editEvent, kernel.JobHandle) {
		return event, ex.Schedule(edit, kernel.NoArg{}, in).Handle()
	})
	read := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Read[platform.FS], values kernel.Read[*platform.Values]) kernel.NoResult {
		h.read(filesystem.Get(), values.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
	})
	write := c.RegisterTask2(func(k *kernel.Kernel, _ kernel.NoArg, filesystem kernel.Write[platform.FS], values kernel.Write[*platform.Values]) kernel.NoResult {
		h.write(platform.ElevateFileAccess(filesystem), values.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event writeEvent) (writeEvent, kernel.JobHandle) {
		return event, ex.Schedule(write, kernel.NoArg{}, in).Handle()
	})
	useKeyboard := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Write[platform.OnScreenKeyboard]) kernel.NoResult {
		h.useKeyboard(platform.ElevateOnScreenKeyboard(keyboard))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event useKeyboardEvent) (useKeyboardEvent, kernel.JobHandle) {
		return event, ex.Schedule(useKeyboard, kernel.NoArg{}, in).Handle()
	})
	readKeyboard := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, keyboard kernel.Read[platform.OnScreenKeyboard]) kernel.NoResult {
		h.readKeyboard(keyboard.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readKeyboardEvent) (readKeyboardEvent, kernel.JobHandle) {
		return event, ex.Schedule(readKeyboard, kernel.NoArg{}, in).Handle()
	})
	openURL := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, opener kernel.Read[platform.URLOpener]) kernel.NoResult {
		h.openURL(opener.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event openURLEvent) (openURLEvent, kernel.JobHandle) {
		return event, ex.Schedule(openURL, kernel.NoArg{}, in).Handle()
	})
	readOperatingSystem := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, system kernel.Read[platform.OperatingSystem]) kernel.NoResult {
		answered := system.Get()
		h.operatingSystem = fixedOperatingSystem{answered.Name(), answered.Version(), answered.DeviceModel(), answered.DeviceManufacturer()}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readOperatingSystemEvent) (readOperatingSystemEvent, kernel.JobHandle) {
		return event, ex.Schedule(readOperatingSystem, kernel.NoArg{}, in).Handle()
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h)
	subscribeRecord[platform.WindowClosedEvent](c, h)
	subscribeRecord[platform.CloseRequestedEvent](c, h)
	subscribeRecord[platform.FocusEvent](c, h)
	subscribeRecord[platform.ResizeEvent](c, h)
	subscribeRecord[platform.MonitorMetricsEvent](c, h)
	subscribeRecord[platform.SafeAreaEvent](c, h)
	subscribeRecord[platform.OrientationEvent](c, h)
	subscribeRecord[platform.NativeHandleEvent](c, h)
	subscribeRecord[platform.ApplicationSuspendedEvent](c, h)
	subscribeRecord[platform.ApplicationResumedEvent](c, h)
	subscribeRecord[platform.LowMemoryEvent](c, h)
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event platform.CloseRequestedEvent) (platform.CloseRequestedEvent, kernel.JobHandle) {
		h.mutex.Lock()
		defer h.mutex.Unlock()
		event.Cancel = h.cancelCloses
		return event, in
	})
	return nil
}

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(source kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.errors = append(h.errors, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

// subscribeRecord records every E into h.published.
func subscribeRecord[E any](c *kernel.Configurator, h *harness) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		defer h.mutex.Unlock()
		h.published = append(h.published, event)
		return event, in
	})
}

// spawn spawns the fake, platform and the harness, the fake listed first,
// as an implementation is. The supervisor quits when the test ends.
func spawn(t *testing.T, f *fake) *harness {
	t.Helper()
	return spawnConfigured(t, f, platform.Config{})
}

// spawnConfigured spawns as spawn does, platform configured with config.
func spawnConfigured(t *testing.T, f *fake, config platform.Config) *harness {
	t.Helper()
	return spawnWith(t, f, map[kernel.PluginName]any{platform.PluginName: &config})
}

// spawnWith spawns the fake, platform, plugins and the harness, configured
// with configs. The supervisor quits when the test ends.
func spawnWith(t *testing.T, f *fake, configs map[kernel.PluginName]any, plugins ...kernel.Plugin) *harness {
	t.Helper()
	h := &harness{t: t, fake: f}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Terminate)
	id, err := h.supervisor.Spawn(configs, 2, append([]kernel.Plugin{f, platform.NewPlugin()}, append(plugins, h)...)...)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	return h
}

// pump runs ProcessEvents once, ticking the main thread, as main does, until
// it finishes.
func (h *harness) pump() {
	h.t.Helper()
	_, out := h.kernel.Publish(pumpEvent{})
	h.wait(out)
}

// change runs edit on the manager under its write lock, and waits for it.
func (h *harness) change(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	_, out := h.kernel.Publish(editEvent{})
	h.wait(out)
}

// reading runs read under the read locks, and waits for it.
func (h *harness) reading(read func(filesystem platform.FS, values *platform.Values)) {
	h.t.Helper()
	h.read = read
	_, out := h.kernel.Publish(readEvent{})
	h.wait(out)
}

// writing runs write under the write locks, and waits for it.
func (h *harness) writing(write func(filesystem platform.WriteFS, values *platform.Values)) {
	h.t.Helper()
	h.write = write
	_, out := h.kernel.Publish(writeEvent{})
	h.wait(out)
}

// usingKeyboard runs use under the on-screen keyboard's write lock, and
// waits for it.
func (h *harness) usingKeyboard(use func(keyboard platform.WriteOnScreenKeyboard)) {
	h.t.Helper()
	h.useKeyboard = use
	_, out := h.kernel.Publish(useKeyboardEvent{})
	h.wait(out)
}

// coveredArea answers the on-screen keyboard's covered area in window, read
// under its read lock.
func (h *harness) coveredArea(window platform.Window) platform.Rect {
	h.t.Helper()
	var area platform.Rect
	h.readKeyboard = func(keyboard platform.OnScreenKeyboard) { area = keyboard.CoveredArea(window) }
	_, out := h.kernel.Publish(readKeyboardEvent{})
	h.wait(out)
	return area
}

// openingURL runs openURL under the URLOpener's read lock, and waits for it.
func (h *harness) openingURL(openURL func(opener platform.URLOpener)) {
	h.t.Helper()
	h.openURL = openURL
	_, out := h.kernel.Publish(openURLEvent{})
	h.wait(out)
}

// readOperatingSystem answers what the OperatingSystem answers, read under
// its read lock.
func (h *harness) readOperatingSystem() fixedOperatingSystem {
	h.t.Helper()
	_, out := h.kernel.Publish(readOperatingSystemEvent{})
	h.wait(out)
	return h.operatingSystem
}

// open adds entry to the request and answers its Window.
func (h *harness) open(entry platform.WindowEntry) platform.Window {
	h.t.Helper()
	var window platform.Window
	h.change(func(manager *platform.WindowManager) { window = manager.Open(entry) })
	return window
}

// entry answers window's request entry.
func (h *harness) entry(window platform.Window) (platform.WindowEntry, bool) {
	h.t.Helper()
	var entry platform.WindowEntry
	var ok bool
	h.change(func(manager *platform.WindowManager) { entry, ok = manager.Entry(window) })
	return entry, ok
}

// wait ticks the main thread until out has finished.
func (h *harness) wait(out kernel.JobHandle) {
	h.t.Helper()
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	deadline := time.Now().Add(5 * time.Second)
	for {
		h.supervisor.TickMainThread()
		select {
		case <-signal.C():
			return
		default:
		}
		if time.Now().After(deadline) {
			h.t.Fatal("a job did not finish in 5s")
		}
		runtime.Gosched()
	}
}

// awaitTermination ticks the main thread until the supervisor is done, and
// answers false when that takes over 5s.
func (h *harness) awaitTermination() bool {
	h.t.Helper()
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); runtime.Gosched() {
		h.supervisor.TickMainThread()
		select {
		case <-h.supervisor.Done():
			return true
		default:
		}
	}
	return false
}

// takePublished answers the events published since the last call.
func (h *harness) takePublished() []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	published := h.published
	h.published = nil
	return published
}

// openFocused opens a window, pumps it open and focused, and drops what that
// published.
func openFocused(t *testing.T, h *harness) platform.Window {
	t.Helper()
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: true})
	h.pump()
	want := []any{platform.WindowOpenedEvent{Window: window}, platform.FocusEvent{Window: window, Focused: true}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("opening and focusing published %v, want %v", got, want)
	}
	if !h.manager.IsFocused(window) {
		t.Fatal("the window is not focused after the focus change")
	}
	return window
}

func TestWindowOpensOnTheNextPumpAndClosesWhenRemoved(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 640, Height: 480}})
	if window == (platform.Window{}) {
		t.Fatal("Open answered the zero Window")
	}
	if h.manager.IsOpen(window) {
		t.Fatal("the window is open before any pump")
	}

	h.pump()
	if !h.manager.IsOpen(window) {
		t.Fatal("the window is not open after the pump")
	}
	if got, want := h.manager.Size(window), (platform.Size{Width: 640, Height: 480}); got != want {
		t.Errorf("size is %v, want %v", got, want)
	}
	if got, want := h.manager.FramebufferSize(window), (platform.Size{Width: 1280, Height: 960}); got != want {
		t.Errorf("framebuffer size is %v, want %v", got, want)
	}
	if got := h.manager.Scale(window); got != 2 {
		t.Errorf("scale is %v, want 2", got)
	}
	if got, want := h.manager.Native(window), (platform.NativeHandle{System: platform.WindowSystemX11, Display: 1, Window: h.fake.nextNative}); got != want {
		t.Errorf("the native handle is %v, want the one the window opened with, %v", got, want)
	}
	if got, want := h.takePublished(), []any{platform.WindowOpenedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(window) })
	h.pump()
	if h.manager.IsOpen(window) {
		t.Fatal("the window is open after its entry was removed")
	}
	if got, want := h.takePublished(), []any{platform.WindowClosedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
	if got, want := h.fake.calls, []string{"open main", "close"}; !slices.Equal(got, want) {
		t.Fatalf("the fake was called %v, want %v", got, want)
	}
}

func TestPumpAppliesOnlyWhatChanged(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "first"})
	h.change(func(manager *platform.WindowManager) {
		manager.Change(window, platform.WindowEntry{Title: "second"})
	})
	h.pump()
	h.pump()
	for _, title := range []string{"third", "fourth"} {
		h.change(func(manager *platform.WindowManager) { manager.SetTitle(window, title) })
	}
	h.pump()
	h.pump()
	want := []string{"open second", fmt.Sprintf("change %v to %v", platform.WindowEntry{Title: "second"}, platform.WindowEntry{Title: "fourth"})}
	if got := h.fake.calls; !slices.Equal(got, want) {
		t.Fatalf("the fake was called %v, want %v", got, want)
	}
	if got, want := h.takePublished(), []any{platform.WindowOpenedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the pumps published %v, want %v", got, want)
	}
}

func TestSettersChangeOneFieldEach(t *testing.T) {
	h := spawn(t, newFake())
	opened := platform.WindowEntry{Title: "main", Size: platform.Size{Width: 640, Height: 480}}
	window := h.open(opened)
	h.pump()

	h.change(func(manager *platform.WindowManager) {
		manager.SetTitle(window, "renamed")
		manager.SetSize(window, platform.Size{Width: 800, Height: 600})
		manager.SetFullscreen(window, true)
		manager.SetHidden(window, true)
	})
	h.pump()
	changed := platform.WindowEntry{Title: "renamed", Size: platform.Size{Width: 800, Height: 600}, Fullscreen: true, Hidden: true}
	if got, want := h.fake.calls, []string{"open main", fmt.Sprintf("change %v to %v", opened, changed)}; !slices.Equal(got, want) {
		t.Fatalf("the fake was called %v, want %v", got, want)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(window) })
	var answers []bool
	h.change(func(manager *platform.WindowManager) {
		answers = append(answers,
			manager.SetTitle(window, "closed"),
			manager.SetSize(window, platform.Size{}),
			manager.SetFullscreen(window, false),
			manager.SetHidden(window, false),
		)
	})
	if slices.Contains(answers, true) {
		t.Fatalf("setters on a closed window answered %v, want all false", answers)
	}
}

func TestHandleKeptPastCloseNamesNothing(t *testing.T) {
	h := spawn(t, newFake())
	closed := h.open(platform.WindowEntry{Title: "closed"})
	h.pump()
	h.change(func(manager *platform.WindowManager) { manager.Close(closed) })
	reopened := h.open(platform.WindowEntry{Title: "reopened"})
	h.change(func(manager *platform.WindowManager) {
		manager.Change(closed, platform.WindowEntry{Title: "through the old handle"})
	})
	h.pump()

	if closed == reopened {
		t.Fatal("the window opened after a close got the closed one's handle")
	}
	if h.manager.IsOpen(closed) {
		t.Error("the closed window's handle names an open window")
	}
	if !h.manager.IsOpen(reopened) {
		t.Error("the reopened window is not open")
	}
	if _, ok := h.entry(closed); ok {
		t.Error("the closed window's handle names a request entry")
	}
	if entry, _ := h.entry(reopened); entry.Title != "reopened" {
		t.Errorf("a change through the closed handle reached the reopened window: its title is %q", entry.Title)
	}
	want := []any{
		platform.WindowOpenedEvent{Window: closed},
		platform.WindowClosedEvent{Window: closed},
		platform.WindowOpenedEvent{Window: reopened},
	}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pumps published %v, want %v", got, want)
	}
}

func TestACloseRequestNobodyCancelsClosesTheWindowAndTheLastTerminates(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: window})
	h.pump()
	if got, want := h.takePublished(), []any{platform.CloseRequestedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
	if !h.awaitTermination() {
		t.Fatal("the application runs on after its last window's close request, want it terminated")
	}
}

func TestTheCloseOfOneOfTwoWindowsClosesThatOneAlone(t *testing.T) {
	h := spawn(t, newFake())
	closed := h.open(platform.WindowEntry{Title: "closed"})
	kept := h.open(platform.WindowEntry{Title: "kept"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: closed})
	h.pump()
	h.pump()
	want := []any{platform.CloseRequestedEvent{Window: closed}, platform.WindowClosedEvent{Window: closed}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pumps published %v, want %v", got, want)
	}
	if _, ok := h.entry(closed); ok {
		t.Error("the window asked to close kept its entry")
	}
	if !h.manager.IsOpen(kept) {
		t.Error("the other window closed with the one asked to close")
	}
	if h.supervisor.GetKernel(h.kernel.ID()) == nil {
		t.Fatal("the close of one of two windows ended the kernel")
	}

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: kept})
	h.pump()
	if !h.awaitTermination() {
		t.Fatal("the application runs on after the close request of the window left, want it terminated")
	}
}

func TestACancelledCloseRequestKeepsTheWindowAndTheApplication(t *testing.T) {
	h := spawn(t, newFake())
	h.cancelCloses = true
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: window},
		platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: window, Forced: true},
	)
	h.pump()
	h.pump()
	want := []any{platform.CloseRequestedEvent{Window: window}, platform.CloseRequestedEvent{Window: window, Forced: true}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pumps published %v, want %v", got, want)
	}
	if !h.manager.IsOpen(window) {
		t.Error("a cancelled close request closed the window")
	}
	if _, ok := h.entry(window); !ok {
		t.Error("a cancelled close request removed the window's entry")
	}
	if got, want := h.fake.calls, []string{"open main"}; !slices.Equal(got, want) {
		t.Errorf("the fake was called %v, want %v", got, want)
	}
	if h.supervisor.GetKernel(h.kernel.ID()) == nil {
		t.Fatal("a cancelled close request ended the kernel")
	}
}

func TestWindowClosedByItselfIsClosed(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeClosed, Window: window})
	h.pump()
	if got, want := h.takePublished(), []any{platform.WindowClosedEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
	if h.manager.IsOpen(window) {
		t.Fatal("the window is open after it closed by itself")
	}
	if _, ok := h.entry(window); ok {
		t.Fatal("the window's entry outlived its close")
	}
	h.pump()
	if got, want := h.fake.calls, []string{"open main"}; !slices.Equal(got, want) {
		t.Fatalf("the fake was called %v, want %v", got, want)
	}
}

func TestAWindowChangeNamingAnUnknownWindowPanics(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeCloseRequested, Window: window},
		platform.WindowChange{Kind: platform.WindowChangeCloseRequested},
	)
	h.pump()
	h.mutex.Lock()
	errors := slices.Clone(h.errors)
	h.mutex.Unlock()
	if len(errors) != 1 || !strings.Contains(errors[0].Error(), "platform: a window change names") {
		t.Fatalf("the pump logged %v, want its panic over the unknown window", errors)
	}
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("the pump published %v from a batch naming an unknown window", got)
	}
}

func TestAFocusChangeReachesTheWindowState(t *testing.T) {
	h := spawn(t, newFake())
	window := openFocused(t, h)

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window})
	h.pump()
	if got, want := h.takePublished(), []any{platform.FocusEvent{Window: window}}; !slices.Equal(got, want) {
		t.Fatalf("the focus loss published %v, want %v", got, want)
	}
	if h.manager.IsFocused(window) {
		t.Error("the window is focused after focus loss")
	}
}

func TestTheApplicationsSuspendAndResumeArePublishedInOrderWithTheWindowChanges(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	restored := platform.WindowChange{Kind: platform.WindowChangeResize, Window: window, Size: platform.Size{Width: 820, Height: 360}, FramebufferSize: platform.Size{Width: 1640, Height: 720}, Scale: 2}
	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeResize, Window: window},
		platform.WindowChange{Kind: platform.WindowChangeApplicationSuspended},
		platform.WindowChange{Kind: platform.WindowChangeApplicationResumed},
		restored,
	)
	h.pump()
	want := []any{
		platform.ResizeEvent{Window: window},
		platform.ApplicationSuspendedEvent{},
		platform.ApplicationResumedEvent{},
		platform.ResizeEvent{Window: window, Size: restored.Size, FramebufferSize: restored.FramebufferSize, Scale: restored.Scale},
	}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
}

func TestLowMemoryIsPublishedOnceInOrderWithTheWindowChanges(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: true},
		platform.WindowChange{Kind: platform.WindowChangeLowMemory},
		platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window},
	)
	h.pump()
	want := []any{
		platform.FocusEvent{Window: window, Focused: true},
		platform.LowMemoryEvent{},
		platform.FocusEvent{Window: window},
	}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Errorf("the next pump published %v, want nothing", got)
	}
}

func TestTheWindowStateAnswersEveryWindowItKnows(t *testing.T) {
	h := spawn(t, newFake())
	first := h.open(platform.WindowEntry{Title: "first"})
	second := h.open(platform.WindowEntry{Title: "second"})
	if got := h.manager.AppendWindows(nil); len(got) != 0 {
		t.Errorf("the window state knows %v before any pump", got)
	}
	h.pump()
	if got, want := h.manager.AppendWindows(nil), []platform.Window{first, second}; !slices.Equal(got, want) {
		t.Errorf("the window state knows %v, want %v", got, want)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(first) })
	h.pump()
	if got, want := h.manager.AppendWindows(nil), []platform.Window{second}; !slices.Equal(got, want) {
		t.Errorf("the window state knows %v after the close, want %v", got, want)
	}
}

func TestTheWindowStateAnswersTheFirstWindowOpenedOfThoseStillOpen(t *testing.T) {
	h := spawn(t, newFake())
	if got := h.manager.FirstOpenWindow(); got != (platform.Window{}) {
		t.Errorf("the first open window is %v before any opened, want none", got)
	}
	// The fake drops the opening of the window asked for first, so the window
	// state knows it before the others without its being open.
	h.fake.dropOpenings = true
	h.open(platform.WindowEntry{Title: "never opened"})
	h.pump()
	h.fake.dropOpenings = false
	first := h.open(platform.WindowEntry{Title: "first"})
	second := h.open(platform.WindowEntry{Title: "second"})
	h.pump()
	if got := h.manager.FirstOpenWindow(); got != first {
		t.Errorf("the first open window is %v, want the first opened, %v", got, first)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(first) })
	h.pump()
	if got := h.manager.FirstOpenWindow(); got != second {
		t.Errorf("the first open window is %v once the first closed, want the next opened, %v", got, second)
	}

	h.change(func(manager *platform.WindowManager) { manager.Close(second) })
	h.pump()
	if got := h.manager.FirstOpenWindow(); got != (platform.Window{}) {
		t.Errorf("the first open window is %v once every opened window closed, want none", got)
	}
}

func TestTheFirstOpenWindowAllocatesNothingHoweverManyWindowsAreOpen(t *testing.T) {
	h := spawn(t, newFake())
	h.change(func(manager *platform.WindowManager) {
		for range 16 {
			manager.Open(platform.WindowEntry{Title: "many"})
		}
	})
	h.pump()
	if allocations := testing.AllocsPerRun(10, func() { h.manager.FirstOpenWindow() }); allocations != 0 {
		t.Errorf("answering the first of 16 open windows allocated %v times, want none", allocations)
	}
}

func TestAResizeReachesTheWindowStateInWindowSpace(t *testing.T) {
	h := spawn(t, newFake())
	window := openFocused(t, h)
	if got := h.manager.Scale(window); got != 2 {
		t.Fatalf("the fake opened a window at scale %v, want 2", got)
	}

	resize := platform.WindowChange{Kind: platform.WindowChangeResize, Window: window, Size: platform.Size{Width: 300, Height: 200}, FramebufferSize: platform.Size{Width: 900, Height: 600}, Scale: 3}
	h.fake.windowChanges = append(h.fake.windowChanges, resize)
	h.pump()
	want := []any{platform.ResizeEvent{Window: window, Size: platform.Size{Width: 300, Height: 200}, FramebufferSize: platform.Size{Width: 900, Height: 600}, Scale: 3}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pump published\n%v\nwant\n%v", got, want)
	}
	if got := h.manager.Size(window); got != (platform.Size{Width: 300, Height: 200}) {
		t.Errorf("the window state's size is %v", got)
	}
	if got := h.manager.FramebufferSize(window); got != (platform.Size{Width: 900, Height: 600}) {
		t.Errorf("the window state's framebuffer size is %v", got)
	}
	if got := h.manager.Scale(window); got != 3 {
		t.Errorf("the window state's scale is %v", got)
	}
}

func TestASafeAreaReportedIsPublishedWhenItChangesAndAnswered(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 800, Height: 400}})
	h.pump()
	h.takePublished()

	notched := platform.Rect{X: 32, Y: 0, Width: 720, Height: 400}
	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeFocus, Window: window, Focused: true},
		platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: notched},
	)
	h.pump()
	want := []any{platform.FocusEvent{Window: window, Focused: true}, platform.SafeAreaEvent{Window: window, Area: notched}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the pump published %v, want %v", got, want)
	}
	if got := h.manager.SafeArea(window); got != notched {
		t.Fatalf("SafeArea = %v, want %v", got, notched)
	}

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: notched})
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("the same safe area reported again published %v", got)
	}

	turned := platform.Rect{X: 48, Y: 0, Width: 720, Height: 400}
	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: turned})
	h.pump()
	want = []any{platform.SafeAreaEvent{Window: window, Area: turned}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("a changed safe area published %v, want %v", got, want)
	}
	if got := h.manager.SafeArea(window); got != turned {
		t.Errorf("SafeArea = %v, want %v", got, turned)
	}
}

func TestSetOrientationsReachesTheWindowsChangeAndZeroAsksNothing(t *testing.T) {
	h := spawn(t, newFake())
	opened := platform.WindowEntry{Title: "main"}
	window := h.open(opened)
	h.pump()
	h.change(func(manager *platform.WindowManager) { manager.SetOrientations(window, 0) })
	h.pump()
	if got, want := h.fake.calls, []string{"open main"}; !slices.Equal(got, want) {
		t.Fatalf("zero orientations on a window opened with none called the fake %v, want %v", got, want)
	}

	h.change(func(manager *platform.WindowManager) {
		manager.SetOrientations(window, platform.OrientationFlagPortrait)
	})
	if entry, _ := h.entry(window); entry.Orientations != platform.OrientationFlagPortrait {
		t.Fatalf("the entry's orientations are %b after SetOrientations, want portrait", entry.Orientations)
	}
	h.pump()
	portrait := platform.WindowEntry{Title: "main", Orientations: platform.OrientationFlagPortrait}
	want := []string{"open main", fmt.Sprintf("change %v to %v", opened, portrait)}
	if got := h.fake.calls; !slices.Equal(got, want) {
		t.Fatalf("the fake was called %v, want %v", got, want)
	}

	var answered bool
	h.change(func(manager *platform.WindowManager) {
		manager.Close(window)
		answered = manager.SetOrientations(window, platform.OrientationFlagLandscape)
	})
	if answered {
		t.Error("SetOrientations on a closed window answered true")
	}
}

func TestAnOrientationIsPublishedBeforeTheResizeAndSafeAreaOfItsTurnAndAnswered(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 400, Height: 800}})
	if orientation, reversed := h.manager.Orientation(window); orientation != 0 || reversed {
		t.Fatalf("Orientation of a window not open = %b, %v, want zero flags", orientation, reversed)
	}
	h.pump()
	if orientation, reversed := h.manager.Orientation(window); orientation != 0 || reversed {
		t.Fatalf("Orientation of a window none was reported for = %b, %v, want zero flags", orientation, reversed)
	}
	h.takePublished()

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeOrientation, Window: window, Orientation: platform.OrientationFlagPortrait})
	h.pump()
	want := []any{platform.OrientationEvent{Window: window, Orientation: platform.OrientationFlagPortrait}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the first orientation published %v, want %v", got, want)
	}

	safeArea := platform.Rect{X: 32, Width: 736, Height: 400}
	h.fake.windowChanges = append(h.fake.windowChanges,
		platform.WindowChange{Kind: platform.WindowChangeOrientation, Window: window, Orientation: platform.OrientationFlagLandscape, Reversed: true},
		platform.WindowChange{Kind: platform.WindowChangeResize, Window: window, Size: platform.Size{Width: 800, Height: 400}, FramebufferSize: platform.Size{Width: 1600, Height: 800}, Scale: 2},
		platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: safeArea},
	)
	h.pump()
	want = []any{
		platform.OrientationEvent{Window: window, Orientation: platform.OrientationFlagLandscape, Reversed: true},
		platform.ResizeEvent{Window: window, Size: platform.Size{Width: 800, Height: 400}, FramebufferSize: platform.Size{Width: 1600, Height: 800}, Scale: 2},
		platform.SafeAreaEvent{Window: window, Area: safeArea},
	}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("a turn published\n%v\nwant\n%v", got, want)
	}
	if orientation, reversed := h.manager.Orientation(window); orientation != platform.OrientationFlagLandscape || !reversed {
		t.Errorf("Orientation = %b, %v, want reversed landscape", orientation, reversed)
	}
}

func TestAnOrientationChangeHoldingOtherThanOneFlagPanics(t *testing.T) {
	for _, orientation := range []platform.OrientationFlags{0, platform.OrientationFlagLandscape | platform.OrientationFlagPortrait} {
		h := spawn(t, newFake())
		window := h.open(platform.WindowEntry{Title: "main"})
		h.pump()
		h.takePublished()

		h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeOrientation, Window: window, Orientation: orientation})
		h.pump()
		h.mutex.Lock()
		errors := slices.Clone(h.errors)
		h.mutex.Unlock()
		if len(errors) != 1 || !strings.Contains(errors[0].Error(), "not exactly one") {
			t.Fatalf("an orientation change of %b logged %v, want its panic", orientation, errors)
		}
		if got := h.takePublished(); len(got) != 0 {
			t.Fatalf("an orientation change of %b published %v", orientation, got)
		}
	}
}

func TestASafeAreaNeverReportedIsTheWholeWindowAndFollowsItsSize(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main", Size: platform.Size{Width: 800, Height: 400}})
	if got := h.manager.SafeArea(window); got != (platform.Rect{}) {
		t.Fatalf("SafeArea of a window not open yet = %v, want the zero Rect", got)
	}
	h.pump()
	h.takePublished()
	if got, want := h.manager.SafeArea(window), (platform.Rect{Width: 800, Height: 400}); got != want {
		t.Fatalf("SafeArea = %v, want the whole window, %v", got, want)
	}

	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeResize, Window: window, Size: platform.Size{Width: 300, Height: 200}, FramebufferSize: platform.Size{Width: 600, Height: 400}, Scale: 2})
	h.pump()
	want := []any{platform.ResizeEvent{Window: window, Size: platform.Size{Width: 300, Height: 200}, FramebufferSize: platform.Size{Width: 600, Height: 400}, Scale: 2}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("the resize published %v, want %v", got, want)
	}
	if got, want := h.manager.SafeArea(window), (platform.Rect{Width: 300, Height: 200}); got != want {
		t.Errorf("SafeArea after the resize = %v, want the whole window, %v", got, want)
	}

	whole := platform.Rect{Width: 300, Height: 200}
	h.fake.windowChanges = append(h.fake.windowChanges, platform.WindowChange{Kind: platform.WindowChangeSafeArea, Window: window, SafeArea: whole})
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Errorf("a safe area reported as the whole window it was published %v", got)
	}
}

func TestTheMonitorIsPublishedAfterTheWindowOpensAndWhenItChanges(t *testing.T) {
	h := spawn(t, newFake())
	window := h.open(platform.WindowEntry{Title: "main"})
	fullHD := platform.MonitorMetrics{Size: platform.Size{Width: 1920, Height: 1080}, Scale: 1}
	h.fake.monitors[window] = fullHD
	if _, known := h.manager.MonitorMetrics(window); known {
		t.Fatal("the monitor is known before the window opens")
	}

	h.pump()
	want := []any{platform.WindowOpenedEvent{Window: window}, platform.MonitorMetricsEvent{Window: window, Metrics: fullHD}}
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("opening published %v, want %v", got, want)
	}
	if got, known := h.manager.MonitorMetrics(window); !known || got != fullHD {
		t.Fatalf("the window state's monitor is %v, %v, want %v", got, known, fullHD)
	}

	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("a pump with the monitor unchanged published %v", got)
	}

	for _, moved := range []platform.MonitorMetrics{
		{Size: platform.Size{Width: 2560, Height: 1440}, Scale: 1},
		{Size: platform.Size{Width: 2560, Height: 1440}, Scale: 1.5},
	} {
		h.fake.monitors[window] = moved
		h.pump()
		want := []any{platform.MonitorMetricsEvent{Window: window, Metrics: moved}}
		if got := h.takePublished(); !slices.Equal(got, want) {
			t.Fatalf("the change to %v published %v, want %v", moved, got, want)
		}
		if got, _ := h.manager.MonitorMetrics(window); got != moved {
			t.Errorf("the window state's monitor is %v, want %v", got, moved)
		}
	}
}

func TestAMonitorTheWindowsCannotTellIsUnknownAndNeverPublished(t *testing.T) {
	h := spawn(t, newFake())
	window := openFocused(t, h)
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("an unknown monitor published %v", got)
	}
	if got, known := h.manager.MonitorMetrics(window); known || got != (platform.MonitorMetrics{}) {
		t.Fatalf("an unknown monitor answers %v, %v, want the zero metrics and false", got, known)
	}

	h.fake.dropOpenings = true
	notOpen := h.open(platform.WindowEntry{Title: "not open"})
	h.fake.monitors[notOpen] = platform.MonitorMetrics{Size: platform.Size{Width: 1280, Height: 800}, Scale: 1}
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("the monitor of a window not open published %v", got)
	}
	if _, known := h.manager.MonitorMetrics(notOpen); known {
		t.Error("the monitor of a window not open is known")
	}
}

func TestMonitorsArePublishedInTheOrderTheWindowsOpened(t *testing.T) {
	h := spawn(t, newFake())
	var windows []platform.Window
	h.change(func(manager *platform.WindowManager) {
		for range 8 {
			windows = append(windows, manager.Open(platform.WindowEntry{Title: "many"}))
		}
	})
	var want []any
	for _, window := range windows {
		want = append(want, platform.WindowOpenedEvent{Window: window})
	}
	for index, window := range windows {
		metrics := platform.MonitorMetrics{Size: platform.Size{Width: 1000 + index, Height: 800}, Scale: 1}
		h.fake.monitors[window] = metrics
		want = append(want, platform.MonitorMetricsEvent{Window: window, Metrics: metrics})
	}
	h.pump()
	if got := h.takePublished(); !slices.Equal(got, want) {
		t.Fatalf("opening published\n%v\nwant\n%v", got, want)
	}
}

func TestTheZeroWindowReadsTheOnlyWindow(t *testing.T) {
	h := spawn(t, newFake())
	openFocused(t, h)
	if got := h.manager.Scale(platform.Window{}); got != 2 {
		t.Errorf("the zero window's scale is %v, want the only window's, 2", got)
	}
	if !h.manager.IsFocused(platform.Window{}) || !h.manager.IsOpen(platform.Window{}) {
		t.Error("the zero window does not read the only window, open and focused")
	}
}

func TestTheZeroWindowPanicsUnlessOneWindowIsKnown(t *testing.T) {
	h := spawn(t, newFake())
	expectZeroWindowPanics(t, h, "no window")

	openFocused(t, h)
	h.open(platform.WindowEntry{Title: "second"})
	h.pump()
	expectZeroWindowPanics(t, h, "two windows")
}

// expectZeroWindowPanics checks that every getter given the zero Window
// panics, with the windows known as known says.
func expectZeroWindowPanics(t *testing.T, h *harness, known string) {
	t.Helper()
	getters := map[string]func(){
		"IsOpen":                func() { h.manager.IsOpen(platform.Window{}) },
		"Size":                  func() { h.manager.Size(platform.Window{}) },
		"FramebufferSize":       func() { h.manager.FramebufferSize(platform.Window{}) },
		"Scale":                 func() { h.manager.Scale(platform.Window{}) },
		"Native":                func() { h.manager.Native(platform.Window{}) },
		"IsFocused":             func() { h.manager.IsFocused(platform.Window{}) },
		"AppliedCursorPosition": func() { h.manager.AppliedCursorPosition(platform.Window{}) },
	}
	for name, getter := range getters {
		func() {
			defer func() {
				if recover() == nil {
					t.Errorf("%s of the zero window with %s did not panic", name, known)
				}
			}()
			getter()
		}()
	}
}

func TestSpawnPanicsOnASeamBoundWrongly(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins func() []kernel.Plugin
		want    string
	}{
		{"two window implementations", func() []kernel.Plugin {
			return []kernel.Plugin{newFake(), &secondInstaller{func(c *kernel.Configurator) {
				c.BindSocket(kernel.Fill[platform.WindowsSocket](newFake()))
			}}, platform.NewPlugin()}
		}, `plugin "second" binding platform.WindowsSocket panicked: the socket is already bound, by "fake"`},
		{"two writable filesystems", func() []kernel.Plugin {
			return []kernel.Plugin{newFake(), &secondInstaller{func(c *kernel.Configurator) {
				c.BindSocket(kernel.Fill[platform.WriteFSSocket](&memoryFileSystem{MapFS: fstest.MapFS{}}))
			}}, platform.NewPlugin()}
		}, `plugin "second" binding platform.WriteFSSocket panicked: the socket is already bound, by "fake"`},
		{"a read mount without a FileSystem", func() []kernel.Plugin {
			return []kernel.Plugin{newFake(), platform.NewPlugin(), &secondInstaller{func(c *kernel.Configurator) {
				c.AttachSocket(platform.ReadMountSocket{Priority: 3})
			}}}
		}, "priority 3 has no FS"},
		{"a read mount with an invalid prefix", func() []kernel.Plugin {
			return []kernel.Plugin{newFake(), platform.NewPlugin(), &secondInstaller{func(c *kernel.Configurator) {
				c.AttachSocket(platform.ReadMountSocket{FS: fstest.MapFS{}, Prefix: "cog.render/"})
			}}}
		}, `prefix "cog.render/" is no valid path`},
		{"a read mount prefixed with the root", func() []kernel.Plugin {
			return []kernel.Plugin{newFake(), platform.NewPlugin(), &secondInstaller{func(c *kernel.Configurator) {
				c.AttachSocket(platform.ReadMountSocket{FS: fstest.MapFS{}, Prefix: "."})
			}}}
		}, `prefix "." is no valid path`},
	} {
		t.Run(test.name, func(t *testing.T) {
			s := kernel.NewSupervisor(nil)
			t.Cleanup(s.Terminate)
			defer func() {
				recovered := recover()
				if recovered == nil || !strings.Contains(fmt.Sprint(recovered), test.want) {
					t.Fatalf("Spawn panicked with %v, want a panic saying %q", recovered, test.want)
				}
			}()
			s.Spawn(nil, 1, test.plugins()...)
		})
	}
}

func TestWindowsBoundAfterPlatformOpen(t *testing.T) {
	f := newFake()
	h := &harness{t: t, fake: f}
	h.supervisor = kernel.NewSupervisor(h)
	t.Cleanup(h.supervisor.Terminate)
	id, err := h.supervisor.Spawn(nil, 2, platform.NewPlugin(), h, f)
	if err != nil {
		t.Fatal(err)
	}
	h.kernel = h.supervisor.GetKernel(id)
	window := h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	if got := h.takePublished(); !slices.Equal(got, []any{platform.WindowOpenedEvent{Window: window}}) {
		t.Fatalf("the pump published %v, want the window opened", got)
	}
}

func TestTheFirstPumpKeepsTheDeviceAwakeUnlessTheConfigAllowsItsSleep(t *testing.T) {
	for _, allowed := range []bool{false, true} {
		f := newFake()
		f.deviceSleep = &recordingDeviceSleep{}
		h := spawnConfigured(t, f, platform.Config{AllowDeviceSleep: allowed})
		h.pump()
		h.pump()
		if want := []bool{allowed}; !slices.Equal(f.deviceSleep.calls, want) {
			t.Errorf("two pumps with AllowDeviceSleep %v set the device's sleep allowed %v, want %v", allowed, f.deviceSleep.calls, want)
		}
	}
}

func TestAKernelWithoutWindowsPumpsNothingAndReadsValues(t *testing.T) {
	f := newFake()
	f.installWindows = false
	f.writable.MapFS["config.json"] = &fstest.MapFile{Data: []byte(`{"width": 1280}`)}
	h := spawn(t, f)
	h.open(platform.WindowEntry{Title: "main"})
	h.pump()
	if got := h.takePublished(); len(got) != 0 {
		t.Fatalf("a kernel without windows published %v", got)
	}
	h.mutex.Lock()
	logged := h.errors
	h.mutex.Unlock()
	if len(logged) != 0 {
		t.Fatalf("a kernel without windows logged %v", logged)
	}
	h.reading(func(filesystem platform.FS, values *platform.Values) {
		if value, found, err := values.Get(filesystem, "width"); err != nil || !found || string(value) != "1280" {
			t.Errorf("width gets %s, %v, %v", value, found, err)
		}
	})
}

// secondInstaller is a second plugin, which installs in its Init.
type secondInstaller struct{ install func(c *kernel.Configurator) }

func (*secondInstaller) Name() kernel.PluginName { return "second" }

func (*secondInstaller) Dependencies() []kernel.PluginName { return nil }

func (p *secondInstaller) Init(c *kernel.Configurator, config any) error {
	p.install(c)
	return nil
}

func (*secondInstaller) Start(*kernel.Kernel) error { return nil }

func (*secondInstaller) Stop(*kernel.Kernel) error { return nil }

func (*secondInstaller) Destroy() error { return nil }
