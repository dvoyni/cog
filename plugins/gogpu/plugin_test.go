package gogpu_test

import (
	"bytes"
	"encoding/binary"
	"errors"
	"fmt"
	"image"
	"image/color"
	"os"
	"reflect"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gogpu"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
	"github.com/dvoyni/wgpu"
	"github.com/gogpu/gpucontext"
	"github.com/gogpu/gputypes"
)

// init keeps the main goroutine on the main thread, where TestMain runs what
// the tests send to mainThread: HostLoop starts and stops there.
func init() { runtime.LockOSThread() }

// mainThread takes the functions the tests run on the main thread.
var mainThread = make(chan func())

func TestMain(m *testing.M) {
	exitCode := make(chan int)
	go func() { exitCode <- m.Run() }()
	for {
		select {
		case run := <-mainThread:
			run()
		case code := <-exitCode:
			os.Exit(code)
		}
	}
}

// onMainThread runs run on the main thread, and waits for it.
func onMainThread(run func()) {
	finished := make(chan struct{})
	mainThread <- func() {
		defer close(finished)
		run()
	}
	<-finished
}

// readEvent runs the harness's read under the Device's read lock.
type readEvent struct{}

// pumpEvent runs the harness's edit under the WindowManager's write lock,
// then ProcessEvents.
type pumpEvent struct{}

// readStateEvent runs the harness's readState under input's State's read
// lock.
type readStateEvent struct{}

// useKeyboardEvent runs the harness's useKeyboard under platform's
// OnScreenKeyboard's write lock.
type useKeyboardEvent struct{}

// harness spawns a kernel of metronome, platform, gfx, gogpu and itself from
// the main thread, reads its Device and input's State, edits its WindowManager
// and pumps, draws, records the window, pointer, key and layout events
// platform publishes, gfx's BufferMappedEvent and each capture's picture,
// and quits it, failing the test on every error logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	plugin     *gogpu.Plugin
	read       func(device gfx.Device)
	readState  func(state *input.State)
	edit       func(manager *platform.WindowManager)
	// useKeyboard is what useKeyboardEvent runs.
	useKeyboard func(keyboard platform.WriteOnScreenKeyboard)
	// inputSkipped has pump run no ProcessInput.
	inputSkipped bool
	readFrame    func(event gfx.DrawEvent, device gfx.Device)
	mutex        sync.Mutex
	logged       []error
	published    []any
	quitted      bool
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

// spawn spawns the kernel with gfx's and gogpu's configs, and answers Spawn's
// error. It skips the test on Linux with no display, and where gogpu finds
// no adapter.
func (h *harness) spawn(gfxConfig *gfx.Config, config *gogpu.Config) error {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	var err error
	onMainThread(func() {
		configs := map[kernel.PluginName]any{gfx.PluginName: gfxConfig, gogpu.PluginName: config}
		var id kernel.KernelID
		h.plugin = gogpu.NewPlugin()
		id, err = h.supervisor.Spawn(configs, 2, metronome.NewPlugin(), platform.NewPlugin(), gfx.NewPlugin(), input.NewPlugin(), h.plugin, h)
		h.kernel = h.supervisor.GetKernel(id)
	})
	if err != nil && strings.Contains(err.Error(), "failed to request adapter") {
		h.t.Skip(err)
	}
	return err
}

// mustSpawn spawns as spawn does, and fails the test on an error.
func (h *harness) mustSpawn(gfxConfig *gfx.Config, config *gogpu.Config) {
	h.t.Helper()
	if err := h.spawn(gfxConfig, config); err != nil {
		h.t.Fatal(err)
	}
}

// readDevice runs read over the Device under its read lock, ticking the main
// thread until it has run.
func (h *harness) readDevice(read func(device gfx.Device)) {
	h.t.Helper()
	h.read = read
	publishAndWait(h, readEvent{})
}

// skipOnSoftware skips the test where gogpu picked its software renderer, as it
// does on a machine with no GPU of the backend asked for.
func (h *harness) skipOnSoftware() {
	h.t.Helper()
	var info gfx.AdapterInfo
	h.readDevice(func(device gfx.Device) { info = device.AdapterInfo() })
	if info.Backend == gfx.BackendSoftware {
		h.t.Skipf("gogpu picked %q: no GPU of the backend asked for", info.Name)
	}
}

// readInputState runs read over input's State under its read lock, ticking
// the main thread until it has run.
func (h *harness) readInputState(read func(state *input.State)) {
	h.t.Helper()
	h.readState = read
	publishAndWait(h, readStateEvent{})
}

// useOnScreenKeyboard runs use over platform's on-screen keyboard under its
// write lock, ticking the main thread until it has run.
func (h *harness) useOnScreenKeyboard(use func(keyboard platform.WriteOnScreenKeyboard)) {
	h.t.Helper()
	h.useKeyboard = use
	publishAndWait(h, useKeyboardEvent{})
}

// label answers input's State's label of key, read under its read lock.
func (h *harness) label(key input.Key) rune {
	h.t.Helper()
	var label rune
	h.readInputState(func(state *input.State) { label = state.Label(key) })
	return label
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents and ProcessInput, unless inputSkipped, ticking the main
// thread until they have run. It skips
// the test where the system refused a window because it opens one, as
// Wayland does, dropping that error.
func (h *harness) pump(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	publishAndWait(h, pumpEvent{})
	h.mutex.Lock()
	defer h.mutex.Unlock()
	loggedBefore := len(h.logged)
	h.logged = slices.DeleteFunc(h.logged, func(err error) bool {
		return strings.Contains(err.Error(), "one window is supported")
	})
	if len(h.logged) < loggedBefore {
		h.t.Skip("the system opens one window, and a second was asked for")
	}
}

// draw publishes a beat of the render track, ticking the main thread until
// its frame has presented, with readFrame run over the Device after the
// frame's acquire.
func (h *harness) draw(readFrame func(event gfx.DrawEvent, device gfx.Device)) {
	h.t.Helper()
	h.readFrame = readFrame
	publishAndWait(h, gfx.RenderEvent{})
}

// openShownWindow opens testWindow shown, and draws a frame of it.
func (h *harness) openShownWindow() platform.Window {
	h.t.Helper()
	shown := testWindow
	shown.Hidden = false
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(shown) })
	h.drawFrame(window, nil)
	return window
}

// drawFrame pumps and draws beats, as an application's beats do, until one
// has window's framebuffer, runs readFrame, unless nil, over that beat
// alone, and fails the test when none has in 2s. A window shown gets its
// first framebuffer from a later beat, since its surface is created by a job
// the pump does not wait for, and a Wayland window gets none until a pump
// has read the compositor's frame callback for its last present, which
// comes a beat or more after it.
func (h *harness) drawFrame(window platform.Window, readFrame func(event gfx.DrawEvent, device gfx.Device)) {
	h.t.Helper()
	framed := false
	draw := func(event gfx.DrawEvent, device gfx.Device) {
		framed = device.Framebuffer(event.Frame, window) != gfx.TextureView{}
		if framed && readFrame != nil {
			readFrame(event, device)
		}
	}
	deadline := time.Now().Add(2 * time.Second)
	for !framed && time.Now().Before(deadline) {
		h.pump(nil)
		h.draw(draw)
	}
	if !framed {
		h.t.Fatalf("%v had no framebuffer in 2s", window)
	}
}

// readBack draws beats until buffer's map is published resolved, failing the
// test when none is in 5s or it failed, and answers a copy of its first size
// bytes, unmapping it. Beats with no window shown take no time, so they are
// not counted.
func (h *harness) readBack(buffer gfx.Buffer, size uint64) []byte {
	h.t.Helper()
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); {
		h.draw(nil)
		for _, event := range h.takePublished() {
			if mapped, ok := event.(gfx.BufferMappedEvent); !ok || mapped.Buffer != buffer {
				continue
			} else if mapped.Status != gfx.MapStatusMapped {
				h.t.Fatalf("%v's map was published %v", buffer, mapped.Status)
			}
			var read []byte
			h.readDevice(func(device gfx.Device) {
				mappedRange, err := device.MappedRange(buffer, 0, size)
				if err != nil {
					h.t.Errorf("MappedRange answered %v", err)
					return
				}
				read = bytes.Clone(mappedRange)
				if err := device.UnmapBuffer(buffer); err != nil {
					h.t.Errorf("UnmapBuffer answered %v", err)
				}
			})
			return read
		}
	}
	h.t.Fatalf("no beat in 5s published %v's map", buffer)
	return nil
}

// capture requests window's capture and draws beats clearing it to color
// until its picture is read, failing the test when none is in 5s, or the
// capture holds none. A capture whose beat did not acquire the window, as
// Wayland's beats waiting on the compositor do not, is requested again.
func (h *harness) capture(window platform.Window, color gfx.Color) *image.NRGBA {
	h.t.Helper()
	request := func(device gfx.Device) {
		if err := device.RequestCapture(window); err != nil {
			h.t.Errorf("RequestCapture answered %v", err)
		}
	}
	h.readDevice(request)
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(func(event gfx.DrawEvent, device gfx.Device) { clearFramebuffer(h.t, event, device, window, color) })
		for _, event := range h.takePublished() {
			captured, ok := event.(capturedPicture)
			if !ok {
				continue
			}
			if captured.status == gfx.CaptureStatusNotAcquired {
				h.readDevice(request)
				continue
			}
			if captured.err != nil {
				h.t.Fatalf("reading %v's capture answered %v", window, captured.err)
			}
			return captured.picture
		}
	}
	h.t.Fatalf("no beat in 5s published %v's capture", window)
	return nil
}

// takePublished answers the events recorded since its last call.
func (h *harness) takePublished() []any {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	published := h.published
	h.published = nil
	return published
}

// awaitCursorLock pumps until window's cursor mode in force is Locked, and
// fails the test when it is not in 2s. On Wayland, whose compositor puts a
// lock in force only while the pointer is over the window, where a test
// cannot move it, it skips the test when the pointer is not there.
func (h *harness) awaitCursorLock(window platform.Window) {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("WAYLAND_DISPLAY") != "" {
		pointerInside := false
		h.readInputState(func(state *input.State) { pointerInside = state.IsPointerInside(window) })
		if !pointerInside {
			h.t.Skip("Wayland puts a lock in force only while the pointer is over the window, and it is not")
		}
	}
	if !h.pumpUntil(func(manager *platform.WindowManager) bool {
		return manager.EffectiveCursorMode(window) == platform.CursorModeLocked
	}) {
		h.t.Fatalf("%v's lock never came in force while it has the focus", window)
	}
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

// pumpUntil pumps until done, run over the WindowManager as each pump's
// edit, answers true, which it then answers, and answers false when it has
// not in 2s. Each check sees what the pumps before it reported: the system
// reports a focus change, and so the cursor mode in force, a pump or more
// after it.
func (h *harness) pumpUntil(done func(manager *platform.WindowManager) bool) bool {
	h.t.Helper()
	deadline := time.Now().Add(2 * time.Second)
	reached := false
	for !reached && time.Now().Before(deadline) {
		h.pump(func(manager *platform.WindowManager) { reached = done(manager) })
	}
	return reached
}

// publishAndWait publishes event on the main thread, and ticks it until the
// jobs event scheduled have run, failing the test when that takes over 5s.
func publishAndWait[E any](h *harness, event E) {
	h.t.Helper()
	finished := false
	onMainThread(func() {
		_, out := h.kernel.Publish(event)
		signal := kernel.NewSignal()
		h.kernel.Notify(signal, out)
		finished = h.tickUntil(signal.C())
	})
	if !finished {
		h.t.Fatalf("the jobs of %T did not finish in 5s", event)
	}
}

// subscribeRecord records every E published.
func subscribeRecord[E any](c *kernel.Configurator, h *harness) {
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event E) (E, kernel.JobHandle) {
		h.mutex.Lock()
		h.published = append(h.published, event)
		h.mutex.Unlock()
		return event, in
	})
}

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	finished := false
	onMainThread(func() {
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

func (*harness) Name() kernel.PluginName { return "harness" }

func (*harness) Dependencies() []kernel.PluginName {
	return []kernel.PluginName{gfx.PluginName, platform.PluginName, input.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	read := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, device kernel.Read[gfx.Device]) kernel.NoResult {
		h.read(device.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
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
		if h.inputSkipped {
			return event, pump.Handle()
		}
		return event, ex.Schedule(inputTasks.ProcessInput, kernel.NoArg{}, pump.Handle()).Handle()
	})
	readFrame := c.RegisterTask1(func(k *kernel.Kernel, event gfx.DrawEvent, device kernel.Read[gfx.Device]) kernel.NoResult {
		if h.readFrame != nil {
			h.readFrame(event, device.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		return event, ex.Join(in, ex.Schedule(readFrame, event, event.Ready).Handle())
	})
	subscribeRecord[platform.WindowOpenedEvent](c, h)
	subscribeRecord[platform.WindowClosedEvent](c, h)
	subscribeRecord[platform.CloseRequestedEvent](c, h)
	subscribeRecord[platform.ApplicationSuspendedEvent](c, h)
	subscribeRecord[platform.ApplicationResumedEvent](c, h)
	subscribeRecord[platform.SafeAreaEvent](c, h)
	subscribeRecord[input.PointerEnterEvent](c, h)
	subscribeRecord[input.PointerMoveEvent](c, h)
	subscribeRecord[input.PointerLeaveEvent](c, h)
	subscribeRecord[input.KeyEvent](c, h)
	subscribeRecord[input.TextEvent](c, h)
	subscribeRecord[input.LayoutChangedEvent](c, h)
	subscribeRecord[input.ScrollEvent](c, h)
	subscribeRecord[gfx.BufferMappedEvent](c, h)
	readCapture := c.RegisterTask1(func(k *kernel.Kernel, event gfx.CapturedEvent, device kernel.Read[gfx.Device]) kernel.NoResult {
		picture, err := gfx.ReadCapture(device.Get(), event)
		h.mutex.Lock()
		h.published = append(h.published, capturedPicture{status: event.Status, picture: picture, err: err})
		h.mutex.Unlock()
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.CapturedEvent) (gfx.CapturedEvent, kernel.JobHandle) {
		return event, ex.Schedule(readCapture, event, in).Handle()
	})
	return nil
}

func (*harness) Start(k *kernel.Kernel) error { return nil }

func (*harness) Stop(k *kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(source kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(source kernel.KernelID, message string, args ...any) {}

func (*harness) LogDebug(source kernel.KernelID, message string, args ...any) {}

// capturedPicture is a CapturedEvent's status and what ReadCapture answered
// for it, read in a task its publication joins, before gfx releases its
// buffer.
type capturedPicture struct {
	status  gfx.CaptureStatus
	picture *image.NRGBA
	err     error
}

// defaultBackend is gogpu's backend on this system, GL excluded.
func defaultBackend() gfx.Backend {
	if runtime.GOOS == "darwin" {
		return gfx.BackendMetal
	}
	return gfx.BackendVulkan
}

func TestTheDeviceIsGogpusOnItsAdapter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	h.skipOnSoftware()

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.Name == "" || info.Backend != defaultBackend() {
			t.Errorf("AdapterInfo answered %+v, want a named adapter on %v", info, defaultBackend())
		}
		if features := device.Features(); features != 0 {
			t.Errorf("Features answered %#x, want none", features)
		}
		if limits := device.Limits(); limits != gfx.DefaultLimits() {
			t.Errorf("Limits answered %+v, want the defaults", limits)
		}
	})
}

func TestTheAdaptersBackendAndDeviceTypeAreGputypesNumberedAsGfxs(t *testing.T) {
	backends := map[gfx.Backend]gputypes.Backend{
		gfx.BackendEmpty:         gputypes.BackendEmpty,
		gfx.BackendVulkan:        gputypes.BackendVulkan,
		gfx.BackendMetal:         gputypes.BackendMetal,
		gfx.BackendDX12:          gputypes.BackendDX12,
		gfx.BackendGL:            gputypes.BackendGL,
		gfx.BackendBrowserWebGPU: gputypes.BackendBrowserWebGPU,
		gfx.BackendSoftware:      gputypes.BackendSoftware,
	}
	for backend, want := range backends {
		if uint64(backend) != uint64(want) {
			t.Errorf("gfx's backend %d is gputypes' %v, numbered %d", backend, want, want)
		}
	}
	deviceTypes := map[gfx.DeviceType]gputypes.DeviceType{
		gfx.DeviceTypeOther:         gputypes.DeviceTypeOther,
		gfx.DeviceTypeIntegratedGPU: gputypes.DeviceTypeIntegratedGPU,
		gfx.DeviceTypeDiscreteGPU:   gputypes.DeviceTypeDiscreteGPU,
		gfx.DeviceTypeVirtualGPU:    gputypes.DeviceTypeVirtualGPU,
		gfx.DeviceTypeCPU:           gputypes.DeviceTypeCPU,
	}
	for deviceType, want := range deviceTypes {
		if uint64(deviceType) != uint64(want) {
			t.Errorf("gfx's device type %d is gputypes' %v, numbered %d", deviceType, want, want)
		}
	}
}

func TestConfigBackendPicksTheBackend(t *testing.T) {
	backends := map[string][]gfx.Backend{
		"darwin":  {gfx.BackendMetal},
		"linux":   {gfx.BackendVulkan},
		"windows": {gfx.BackendVulkan, gfx.BackendDX12},
	}[runtime.GOOS]
	for _, backend := range backends {
		t.Run(fmt.Sprint(backend), func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, &gogpu.Config{Backend: backend})
			h.skipOnSoftware()

			h.readDevice(func(device gfx.Device) {
				if info := device.AdapterInfo(); info.Backend != backend {
					t.Errorf("AdapterInfo answered %+v, want %v", info, backend)
				}
			})
			if !h.quit() {
				t.Fatalf("the kernel on %v did not quit in 5s", backend)
			}
		})
	}
}

func TestGLIsNeverChosen(t *testing.T) {
	h := newHarness(t)

	if err := h.spawn(nil, &gogpu.Config{Backend: gfx.BackendGL}); err == nil {
		t.Error("Spawn answered no error for GL")
	}
}

func TestTheKernelQuitsCleanly(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	again := newHarness(t)
	again.mustSpawn(nil, nil)
}

func TestTheURLSocketIsBoundOnDesktop(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	for _, socket := range h.kernel.Describe().Sockets {
		if socket.Type == reflect.TypeFor[platform.URLSocket]() {
			if !slices.Equal(socket.Binders, []kernel.PluginName{gogpu.PluginName}) {
				t.Errorf("platform.URLSocket is bound by %v, want gogpu", socket.Binders)
			}
			return
		}
	}
	t.Error("no plugin declares platform.URLSocket")
}

func TestShadersArePreprocessedByGogpuShader(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	files := fstest.MapFS{
		"main.wgsl":   {Data: []byte("#include common.wgsl\nfn main() {}\n")},
		"common.wgsl": {Data: []byte("const one = 1;\n")},
	}

	h.readDevice(func(device gfx.Device) {
		source, err := device.PreprocessShader(files, "main.wgsl", nil)
		if err != nil || !strings.Contains(source, "const one = 1;") || !strings.Contains(source, "fn main() {}") {
			t.Errorf("PreprocessShader answered %q, %v, want common.wgsl spliced into main.wgsl", source, err)
		}
	})
}

func TestForceFallbackAdapterSpawnsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU || info.Backend != gfx.BackendSoftware {
			t.Errorf("AdapterInfo answered %+v, want wgpu's software adapter", info)
		}
	})
}

func TestAMachineWithNoHardwareAdapterSpawnsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	gogpu.HideHardwareAdapters(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want wgpu's software adapter", info)
		}
	})
}

func TestConfigHardwareAdapterOnlyFailsSpawnOnAMachineWithNoHardwareAdapter(t *testing.T) {
	h := newHarness(t)
	gogpu.HideHardwareAdapters(t)

	if err := h.spawn(nil, &gogpu.Config{HardwareAdapterOnly: true}); !errors.Is(err, wgpu.ErrNoHardwareAdapter) {
		t.Errorf("Spawn answered %v, want %v", err, wgpu.ErrNoHardwareAdapter)
	}
}

func TestALimitBeyondTheAdaptersFailsSpawnNamingIt(t *testing.T) {
	h := newHarness(t)
	limits := gfx.DefaultLimits()
	limits.MaxTextureDimension2D = 1 << 30

	err := h.spawn(&gfx.Config{RequiredLimits: limits}, nil)
	if err == nil || !strings.Contains(err.Error(), "MaxTextureDimension2D") {
		t.Errorf("Spawn answered %v, want an error naming MaxTextureDimension2D", err)
	}
}

// testWindow is a small hidden window, so a run steals no focus. Its title
// holds the process's ID, so a test finding its window by title finds its own,
// not one another test process has open, as a go test ./... running beside
// another does.
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("gogpu test %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}, Hidden: true}

func TestWindowsOpenAndCloseThroughTheWindowManager(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window

	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	// Linux learns the keyboard layout with its first window, as a layout
	// change.
	published := slices.DeleteFunc(h.takePublished(), func(event any) bool { return event == input.LayoutChangedEvent{} })
	if !slices.Equal(published, []any{platform.WindowOpenedEvent{Window: window}}) {
		t.Errorf("opening published %v, want the window opened", published)
	}
	h.pump(func(manager *platform.WindowManager) {
		if !manager.IsOpen(window) || manager.Size(window) != testWindow.Size {
			t.Errorf("the opened window is open %v at %v, want open at %v", manager.IsOpen(window), manager.Size(window), testWindow.Size)
		}
		manager.Close(window)
	})
	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing published %v, want the window closed", published)
	}
}

// TestAnOpenedWindowNamesItsWindowSystemAlone checks the native handle of a
// window gogpu opened: its window system, chosen on Linux as gogpu chooses
// it, and none on Android, with no display or window, since gfx's surface is
// gogpu's own.
func TestAnOpenedWindowNamesItsWindowSystemAlone(t *testing.T) {
	want := map[string]platform.WindowSystem{
		"windows": platform.WindowSystemWindows,
		"darwin":  platform.WindowSystemMacOS,
		"linux":   platform.WindowSystemX11,
	}[runtime.GOOS]
	if runtime.GOOS == "linux" && (os.Getenv("WAYLAND_DISPLAY") != "" || os.Getenv("DISPLAY") == "") {
		want = platform.WindowSystemWayland
	}
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window

	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.pump(func(manager *platform.WindowManager) {
		if got := manager.Native(window); got != (platform.NativeHandle{System: want}) {
			t.Errorf("the opened window's native handle is %+v, want its window system alone, %v", got, want)
		}
	})
}

// TestAShownWindowsMonitorBecomesKnown checks the monitor a shown window is
// on, which Wayland tells once the window entered an output, after its first
// present. On a desktop of one monitor its scale is the window's.
func TestAShownWindowsMonitorBecomesKnown(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	var metrics platform.MonitorMetrics
	known := false
	deadline := time.Now().Add(2 * time.Second)
	for !known && time.Now().Before(deadline) {
		h.pump(func(manager *platform.WindowManager) { metrics, known = manager.MonitorMetrics(window) })
		h.draw(nil)
	}
	if !known {
		t.Fatal("the monitor is unknown 2s after the window was shown")
	}
	h.pump(func(manager *platform.WindowManager) {
		framebuffer := manager.FramebufferSize(window)
		if metrics.Size.Width < framebuffer.Width || metrics.Size.Height < framebuffer.Height {
			t.Errorf("the monitor is %v, smaller than the window's framebuffer, %v", metrics.Size, framebuffer)
		}
		if scale := manager.Scale(window); metrics.Scale != scale {
			t.Errorf("the monitor's scale is %v, want the window's on a desktop of one monitor, %v", metrics.Scale, scale)
		}
	})
}

func TestWhatAWindowHadYetToReportGoesWithItsClose(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, 0, true)
		gogpu.ReportFocus(h.plugin, window, true)
	})
	h.pump(func(manager *platform.WindowManager) { manager.Close(window) })

	if published := h.takePublished(); !slices.Equal(published, []any{platform.WindowClosedEvent{Window: window}}) {
		t.Errorf("closing published %v, want the window closed alone", published)
	}
}

func TestAKeyHeldAsTheFocusedWindowGoesAwayIsPressedAfreshAfterIt(t *testing.T) {
	for _, test := range []struct {
		name string
		// goAway has window go away in the pump it runs.
		goAway func(h *harness, window platform.Window)
	}{
		{"closed by the application", func(h *harness, window platform.Window) {
			h.pump(func(manager *platform.WindowManager) { manager.Close(window) })
		}},
		{"closed by itself", func(h *harness, window platform.Window) {
			onMainThread(func() { gogpu.ReportClosed(h.plugin, window) })
			h.pump(nil)
		}},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)
			var window, next platform.Window
			h.pump(func(manager *platform.WindowManager) {
				window = manager.Open(testWindow)
				next = manager.Open(testWindow)
			})
			onMainThread(func() {
				gogpu.ReportFocus(h.plugin, window, true)
				gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, 0, true)
			})
			h.pump(nil)
			h.takePublished()
			label := h.label(input.KeyW)

			test.goAway(h, window)
			want := []any{
				platform.WindowClosedEvent{Window: window},
				input.KeyEvent{Window: window, Key: input.KeyW, MadeUp: true, Label: label},
			}
			if published := h.takePublished(); !slices.Equal(published, want) {
				t.Errorf("the window going away published %v, want %v", published, want)
			}

			onMainThread(func() { gogpu.ReportKey(h.plugin, next, gpucontext.KeyW, 0, true) })
			h.pump(nil)
			want = []any{input.KeyEvent{Window: next, Key: input.KeyW, Pressed: true, Label: label}}
			if published := h.takePublished(); !slices.Equal(published, want) {
				t.Errorf("the press after it published %v, want %v", published, want)
			}
		})
	}
}

func TestInputIsNotKeptUntilProcessInputFirstRuns(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	h.inputSkipped = true
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	for _, key := range []gpucontext.Key{gpucontext.KeyA, gpucontext.KeyD, gpucontext.KeyW} {
		onMainThread(func() { gogpu.ReportKey(h.plugin, window, key, 0, true) })
		h.pump(nil)
	}
	h.takePublished()

	h.inputSkipped = false
	h.pump(nil)

	for _, event := range h.takePublished() {
		if event, isKey := event.(input.KeyEvent); isKey {
			t.Errorf("the first run published %v, which was reported pumps before it", event)
		}
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyA) || state.IsHeld(input.KeyD) {
			t.Error("the first run holds a key pressed pumps before it")
		}
	})
}

func TestTheUsersCloseIsReportedAndKeepsTheWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	var kept bool
	onMainThread(func() { kept = !gogpu.RequestClose(h.plugin, window) })
	h.pump(nil)

	if !kept {
		t.Error("the close callback answered true, which closes the window")
	}
	if published := h.takePublished(); !slices.Equal(published, []any{platform.CloseRequestedEvent{Window: window}}) {
		t.Errorf("the user's close published %v, want the close requested", published)
	}
	h.pump(func(manager *platform.WindowManager) {
		if !manager.IsOpen(window) {
			t.Error("the window closed at the user's close")
		}
	})
}

func TestTheApplicationsSuspendAndResumeArePublishedInOrderWithTheWindowChanges(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportSuspended(h.plugin)
		gogpu.RequestClose(h.plugin, window)
		gogpu.ReportResumed(h.plugin)
	})
	h.pump(nil)

	want := []any{platform.ApplicationSuspendedEvent{}, platform.CloseRequestedEvent{Window: window}, platform.ApplicationResumedEvent{}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the pump published %v, want %v", published, want)
	}
}

func TestThePointerIsFollowedAcrossTwoWindows(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var first, second platform.Window
	h.pump(func(manager *platform.WindowManager) {
		first = manager.Open(testWindow)
		second = manager.Open(testWindow)
	})
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportPointer(h.plugin, first, gpucontext.PointerEvent{Type: gpucontext.PointerEnter, X: 10, Y: 20})
		gogpu.ReportPointer(h.plugin, first, gpucontext.PointerEvent{Type: gpucontext.PointerMove, X: 30, Y: 40})
		gogpu.ReportPointer(h.plugin, first, gpucontext.PointerEvent{Type: gpucontext.PointerLeave, X: 320, Y: 40})
		gogpu.ReportPointer(h.plugin, second, gpucontext.PointerEvent{Type: gpucontext.PointerEnter, X: 5, Y: 6})
		gogpu.ReportPointer(h.plugin, second, gpucontext.PointerEvent{Type: gpucontext.PointerMove, X: 7, Y: 8})
	})
	h.pump(nil)

	want := []any{
		input.PointerEnterEvent{Window: first},
		input.PointerMoveEvent{Window: first, Position: platform.Point{X: 30, Y: 40}, Delta: platform.Point{X: 20, Y: 20}},
		input.PointerLeaveEvent{Window: first},
		input.PointerEnterEvent{Window: second},
		input.PointerMoveEvent{Window: second, Position: platform.Point{X: 7, Y: 8}, Delta: platform.Point{X: 2, Y: 2}},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the pointer's crossing published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsPointerInside(first) || state.PointerPosition(first) != (platform.Point{X: 30, Y: 40}) {
			t.Errorf("the first window's pointer is inside %v at %v, want outside at its last move", state.IsPointerInside(first), state.PointerPosition(first))
		}
		if !state.IsPointerInside(second) || state.PointerPosition(second) != (platform.Point{X: 7, Y: 8}) {
			t.Errorf("the second window's pointer is inside %v at %v, want inside at its last move", state.IsPointerInside(second), state.PointerPosition(second))
		}
	})
}

func TestALockedCursorsMoveKeepsThePointerInPlaceAndGivesItsDelta(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(window, platform.CursorModeLocked) })

	// A window another test process shows can take the focus, and the lock
	// with it, while the move is pumped, which then reads as an unlocked
	// one. The move is made again once the lock is back in force.
	var moves []any
	for attempt := 0; ; attempt++ {
		if attempt == 5 || !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.IsFocused(window) }) {
			t.Skip("the shown window never kept the focus through a move")
		}
		h.awaitCursorLock(window)
		h.takePublished()

		// gogpu reports a locked move at the window's centre, the mouse's
		// motion in its delta.
		onMainThread(func() {
			gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerEnter, X: 50, Y: 60})
			gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerMove, X: 160, Y: 120, DeltaX: 3, DeltaY: -4})
		})
		h.pump(nil)
		moves = slices.DeleteFunc(h.takePublished(), func(event any) bool {
			_, isMove := event.(input.PointerMoveEvent)
			return !isMove
		})
		locked := false
		h.pump(func(manager *platform.WindowManager) {
			locked = manager.EffectiveCursorMode(window) == platform.CursorModeLocked
		})
		if locked {
			break
		}
	}

	want := []any{input.PointerMoveEvent{Window: window, Position: platform.Point{X: 50, Y: 60}, Delta: platform.Point{X: 3, Y: -4}}}
	if !slices.Equal(moves, want) {
		t.Errorf("the locked move published %v, want %v", moves, want)
	}
}

func TestAButtonIsPressedAndReleasedWhereThePointerIs(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerDown, X: 10, Y: 20, Button: gpucontext.ButtonRight, Modifiers: gpucontext.ModShift})
		gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerUp, X: 30, Y: 40, Button: gpucontext.ButtonRight})
		gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerDown, Button: gpucontext.ButtonEraser})
		gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerDown, Button: gpucontext.ButtonNone})
	})
	h.pump(nil)

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Pressed: true, Modifiers: input.ModifierShift, Position: platform.Point{X: 10, Y: 20}},
		input.KeyEvent{Window: window, Key: input.KeyMouseRight, Position: platform.Point{X: 30, Y: 40}},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the click published %v, want %v", published, want)
	}
	h.pump(nil)
	if published := h.takePublished(); len(published) != 0 {
		t.Errorf("a later pump published %v, want nothing", published)
	}
}

// makeTouch makes the event of type of a finger at x and y, primary or not.
func makeTouch(eventType gpucontext.PointerEventType, primary bool, x, y float64) gpucontext.PointerEvent {
	return gpucontext.PointerEvent{Type: eventType, IsPrimary: primary, PointerType: gpucontext.PointerTypeTouch, X: x, Y: y}
}

func TestTheFirstFingerDrivesThePointerAndAnotherIsIgnored(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	// The second finger goes down while the first is held, and moves on
	// after the first lifts, but no new touch began.
	onMainThread(func() {
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerDown, true, 10, 20))
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerDown, false, 100, 100))
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerMove, true, 15, 25))
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerMove, false, 110, 110))
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerUp, true, 15, 25))
		gogpu.ReportPointer(h.plugin, window, makeTouch(gpucontext.PointerMove, false, 120, 120))
	})
	h.pump(nil)

	want := []any{
		input.PointerEnterEvent{Window: window, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 10, Y: 20}, PointerKind: input.PointerKindTouch},
		input.PointerMoveEvent{Window: window, Position: platform.Point{X: 15, Y: 25}, Delta: platform.Point{X: 5, Y: 5}, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Position: platform.Point{X: 15, Y: 25}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the two fingers published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsPointerInside(window) || state.PointerKind(window) != input.PointerKindTouch {
			t.Errorf("after the lift the pointer is inside %v, driven by %v, want outside, driven by touch", state.IsPointerInside(window), state.PointerKind(window))
		}
	})
}

func TestACancelledStylusReleasesMadeUpAndLeavesAndAMouseIsAMouseAfter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	stylus := makeTouch(gpucontext.PointerDown, true, 40, 50)
	stylus.PointerType = gpucontext.PointerTypePen
	onMainThread(func() {
		gogpu.ReportPointer(h.plugin, window, stylus)
		stylus.Type = gpucontext.PointerCancel
		gogpu.ReportPointer(h.plugin, window, stylus)
	})
	h.pump(nil)

	want := []any{
		input.PointerEnterEvent{Window: window, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, Pressed: true, Position: platform.Point{X: 40, Y: 50}, PointerKind: input.PointerKindTouch},
		input.KeyEvent{Window: window, Key: input.KeyMouseLeft, MadeUp: true, Position: platform.Point{X: 40, Y: 50}, PointerKind: input.PointerKindTouch},
		input.PointerLeaveEvent{Window: window},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the cancelled stylus published %v, want %v", published, want)
	}

	onMainThread(func() {
		gogpu.ReportPointer(h.plugin, window, gpucontext.PointerEvent{Type: gpucontext.PointerEnter, X: 60, Y: 70})
	})
	h.pump(nil)
	if published, want := h.takePublished(), []any{input.PointerEnterEvent{Window: window}}; !slices.Equal(published, want) {
		t.Errorf("the mouse's enter published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.PointerKind(window) != input.PointerKindMouse {
			t.Errorf("after the mouse entered the pointer was driven by %v, want a mouse", state.PointerKind(window))
		}
	})
}

func TestEachKeyIsReportedAsCogsKeyOfTheSameName(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	const reportedCount = 512
	onMainThread(func() {
		for key := range gpucontext.Key(reportedCount) {
			gogpu.ReportKey(h.plugin, window, key, 0, true)
			gogpu.ReportKey(h.plugin, window, key, 0, false)
		}
	})
	h.pump(nil)

	var want []any
	h.readInputState(func(state *input.State) {
		for key := range gpucontext.Key(reportedCount) {
			wantKey, _ := input.ParseKey("Key" + key.String())
			label := state.Label(wantKey)
			want = append(want, input.KeyEvent{Window: window, Key: wantKey, Pressed: true, Label: label}, input.KeyEvent{Window: window, Key: wantKey, Label: label})
		}
	})
	published := h.takePublished()
	if len(published) != len(want) {
		t.Fatalf("%d keys pressed and released published %d events, want %d", reportedCount, len(published), len(want))
	}
	for index := range want {
		if published[index] != want[index] {
			t.Errorf("gogpu's %v published %v, want %v", gpucontext.Key(index/2), published[index], want[index])
		}
	}
}

func TestAKeyPressedAgainWhileHeldIsARepeat(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()
	modifiers := gpucontext.ModShift | gpucontext.ModCapsLock
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Modifiers: input.ModifierShift | input.ModifierCapsLock, Label: h.label(input.KeyW)}
	repeated := pressed
	repeated.Repeat = true
	released := pressed
	released.Pressed = false

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, modifiers, true)
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, modifiers, true)
	})
	h.pump(nil)

	want := []any{pressed, repeated}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("a press and a repeat published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if !state.IsHeld(input.KeyW) || !state.JustPressed(input.KeyW) {
			t.Errorf("KeyW is held %v and just pressed %v, want both", state.IsHeld(input.KeyW), state.JustPressed(input.KeyW))
		}
	})

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, modifiers, true)
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, modifiers, false)
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, modifiers, true)
	})
	h.pump(nil)

	want = []any{repeated, released, pressed}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("a repeat, a release and a press published %v, want %v", published, want)
	}
}

func TestAndroidsBackIsKeyBrowserBack(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyBrowserBack, 0, true)
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyBrowserBack, 0, false)
	})
	h.pump(nil)

	pressed := input.KeyEvent{Window: window, Key: input.KeyBrowserBack, Pressed: true, Label: h.label(input.KeyBrowserBack)}
	released := pressed
	released.Pressed = false
	if published, want := h.takePublished(), []any{pressed, released}; !slices.Equal(published, want) {
		t.Errorf("back down and up published %v, want %v", published, want)
	}
}

func TestAKeyHeldAtAFocusLossIsPressedAfreshAfterIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	onMainThread(func() { gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, 0, true) })
	h.pump(nil)
	onMainThread(func() { gogpu.ReportFocus(h.plugin, window, false) })
	h.pump(nil)
	h.takePublished()

	onMainThread(func() { gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, 0, true) })
	h.pump(nil)

	want := []any{input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the press after the focus loss published %v, want %v", published, want)
	}
}

func TestAKeyThatGoesDownInTheRunThatLosesTheFocusIsReleased(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()
	pressed := input.KeyEvent{Window: window, Key: input.KeyW, Pressed: true, Label: h.label(input.KeyW)}
	released := pressed
	released.Pressed = false
	released.MadeUp = true

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyW, 0, true)
		gogpu.ReportFocus(h.plugin, window, false)
	})
	h.pump(nil)

	want := []any{pressed, released}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("a press and a focus loss in one run published %v, want %v", published, want)
	}
	h.readInputState(func(state *input.State) {
		if state.IsHeld(input.KeyW) {
			t.Error("KeyW is held after the focus loss")
		}
	})
}

func TestEveryLetterKeyIsLabelledByTheLayoutAndEnterAndTheMouseAreNot(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	h.pump(func(manager *platform.WindowManager) { manager.Open(testWindow) })

	h.readInputState(func(state *input.State) {
		for key := input.KeyA; key <= input.KeyZ; key++ {
			if state.Label(key) == 0 {
				t.Errorf("%v has no label, want the character the layout prints on it", key)
			}
		}
		for _, key := range []input.Key{input.KeyEnter, input.KeyF1, input.KeyLeftShift, input.KeyMouseLeft} {
			if label := state.Label(key); label != 0 {
				t.Errorf("%v is labelled %q, want none", key, label)
			}
		}
	})
}

func TestALayoutChangeIsPublishedInOrderWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()
	label := h.label(input.KeyQ)

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyQ, 0, true)
		gogpu.ReportLayoutChanged(h.plugin)
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyQ, 0, false)
	})
	h.pump(nil)

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyQ, Pressed: true, Label: label},
		input.LayoutChangedEvent{},
		input.KeyEvent{Window: window, Key: input.KeyQ, Label: label},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("a press, a layout change and a release published %v, want %v", published, want)
	}
}

func TestTypedTextIsReportedACharacterAtATimeInOrderWithTheKeys(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()
	label := h.label(input.KeyE)

	onMainThread(func() {
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyE, 0, true)
		gogpu.ReportText(h.plugin, window, "é")
		gogpu.ReportKey(h.plugin, window, gpucontext.KeyE, 0, false)
		gogpu.ReportText(h.plugin, window, "a😀")
	})
	h.pump(nil)

	want := []any{
		input.KeyEvent{Window: window, Key: input.KeyE, Pressed: true, Label: label},
		input.TextEvent{Window: window, Char: 'é'},
		input.KeyEvent{Window: window, Key: input.KeyE, Label: label},
		input.TextEvent{Window: window, Char: 'a'},
		input.TextEvent{Window: window, Char: '😀'},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the typing published %v, want %v", published, want)
	}
}

func TestAWheelScrollsInLinesAndATouchpadInPointsWhereThePointerWasAndWithTheModifiersHeld(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })
	h.takePublished()

	onMainThread(func() {
		gogpu.ReportScroll(h.plugin, window, gpucontext.ScrollEvent{X: 10, Y: 20.5, DeltaY: 1, DeltaMode: gpucontext.ScrollDeltaLine, Modifiers: gpucontext.ModShift | gpucontext.ModCapsLock})
		gogpu.ReportScroll(h.plugin, window, gpucontext.ScrollEvent{DeltaX: 2.5, DeltaY: -4, DeltaMode: gpucontext.ScrollDeltaPixel})
	})
	h.pump(nil)

	want := []any{
		input.ScrollEvent{Window: window, Delta: platform.Point{Y: 1}, Lines: true, Position: platform.Point{X: 10, Y: 20.5}, Modifiers: input.ModifierShift | input.ModifierCapsLock},
		input.ScrollEvent{Window: window, Delta: platform.Point{X: 2.5, Y: -4}},
	}
	if published := h.takePublished(); !slices.Equal(published, want) {
		t.Errorf("the scrolls published %v, want %v", published, want)
	}
}

func TestConfigMainWindowOpensAtStart(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, &gogpu.Config{MainWindow: testWindow})

	h.pump(nil)

	// Linux learns the keyboard layout with its first window, as a layout
	// change.
	published := slices.DeleteFunc(h.takePublished(), func(event any) bool { return event == input.LayoutChangedEvent{} })
	if len(published) != 1 {
		t.Fatalf("the first pump published %v, want the main window opened", published)
	}
	if _, ok := published[0].(platform.WindowOpenedEvent); !ok {
		t.Errorf("the first pump published %v, want the main window opened", published)
	}
}

func TestAShownWindowGetsAFramebufferAgainAfterEachPresent(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()

	for range 3 {
		h.drawFrame(window, nil)
	}
}

func TestAHiddenWindowIsSkipped(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })

	h.draw(func(event gfx.DrawEvent, device gfx.Device) {
		if view := device.Framebuffer(event.Frame, window); view != (gfx.TextureView{}) {
			t.Errorf("the hidden window had framebuffer %v, want none", view)
		}
	})
}

func TestShowingAWindowReachesTheOneItNames(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var first, second platform.Window
	h.pump(func(manager *platform.WindowManager) {
		first = manager.Open(testWindow)
		second = manager.Open(testWindow)
	})

	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(second, false) })
	h.drawFrame(second, nil)
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(first, false) })
	h.drawFrame(first, nil)
}

func TestResizingOneOfTwoWindowsChangesItsSizesAloneAndItsSurfaceAtItsNextFrame(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	resized := h.openShownWindow()
	other := h.openShownWindow()
	var framebufferBefore, otherFramebuffer platform.Size
	want := platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) {
		framebufferBefore = manager.FramebufferSize(resized)
		otherFramebuffer = manager.FramebufferSize(other)
		manager.SetSize(resized, want)
	})

	reported := false
	for deadline := time.Now().Add(5 * time.Second); !reported && time.Now().Before(deadline); {
		h.pump(func(manager *platform.WindowManager) { reported = manager.Size(resized) == want })
	}
	if !reported {
		t.Fatalf("no pump in 5s reported %v resized to %v", resized, want)
	}
	var framebuffer platform.Size
	h.pump(func(manager *platform.WindowManager) {
		framebuffer = manager.FramebufferSize(resized)
		if framebuffer == framebufferBefore {
			t.Errorf("the resized window's framebuffer stayed %v", framebuffer)
		}
		if manager.Size(other) != testWindow.Size || manager.FramebufferSize(other) != otherFramebuffer {
			t.Errorf("the other window is %v with a framebuffer of %v, want %v and %v as before", manager.Size(other), manager.FramebufferSize(other), testWindow.Size, otherFramebuffer)
		}
	})
	if size := h.capture(resized, gfx.Color{G: 1, A: 1}).Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
		t.Errorf("the capture after the resize is %v, want the resized framebuffer, %v", size, framebuffer)
	}
}

func TestFocusMovesBetweenTwoWindows(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var first, second platform.Window
	h.pump(func(manager *platform.WindowManager) {
		first = manager.Open(testWindow)
		second = manager.Open(testWindow)
	})

	checkFocusedAlone := func(focused, unfocused platform.Window) {
		t.Helper()
		h.pump(nil)
		h.pump(func(manager *platform.WindowManager) {
			if !manager.IsFocused(focused) || manager.IsFocused(unfocused) {
				t.Errorf("%v is focused %v and %v %v, want %v alone", focused, manager.IsFocused(focused), unfocused, manager.IsFocused(unfocused), focused)
			}
		})
	}

	onMainThread(func() { gogpu.ReportFocus(h.plugin, first, true) })
	checkFocusedAlone(first, second)
	onMainThread(func() {
		gogpu.ReportFocus(h.plugin, first, false)
		gogpu.ReportFocus(h.plugin, second, true)
	})
	checkFocusedAlone(second, first)
}

func TestALockedCursorReadsNormalWhileItsWindowLacksTheFocusAndLockedAfter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	locked := h.openShownWindow()
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorMode(locked, platform.CursorModeLocked) })
	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.IsFocused(locked) }) {
		t.Skip("the shown window never took the focus")
	}

	checkCursorMode := func(want platform.CursorMode, while string) {
		t.Helper()
		var mode platform.CursorMode
		if !h.pumpUntil(func(manager *platform.WindowManager) bool {
			mode = manager.EffectiveCursorMode(locked)
			return mode == want
		}) {
			t.Errorf("the locked window's cursor mode in force is %v %s, want %v", mode, while, want)
		}
	}
	h.awaitCursorLock(locked)
	h.openShownWindow()
	checkCursorMode(platform.CursorModeNormal, "while another window has the focus")
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(locked, true) })
	h.pump(func(manager *platform.WindowManager) { manager.SetHidden(locked, false) })
	// Showing a window gives it the focus where the system lets it: Windows
	// refuses while another process's window holds the foreground.
	if !h.pumpUntil(func(manager *platform.WindowManager) bool { return manager.IsFocused(locked) }) {
		t.Skip("the window shown again never took the focus back")
	}
	checkCursorMode(platform.CursorModeLocked, "once shown again with the focus")
}

func TestTheCursorsShapeAndHidingReachAWindowWithoutAnError(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	var window platform.Window
	h.pump(func(manager *platform.WindowManager) { window = manager.Open(testWindow) })

	h.pump(func(manager *platform.WindowManager) {
		manager.SetCursorShape(window, platform.CursorShapeText)
		manager.SetCursorHidden(window, true)
	})
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorHidden(window, false) })
}

func TestTheCursorMovesWhereAskedOrTheSystemsRefusalIsLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	position := platform.Point{X: 10, Y: 20}
	// A cursor moved in from outside the window enters it, and macOS reports
	// the enter a pump or more later, a few points off. So the cursor is
	// moved in first, and the pointer waited for inside.
	inside := platform.Point{X: 100, Y: 100}
	h.pump(func(manager *platform.WindowManager) { manager.SetCursorPosition(window, inside) })
	entered := false
	for deadline := time.Now().Add(2 * time.Second); !entered && time.Now().Before(deadline); {
		h.pump(nil)
		h.readInputState(func(state *input.State) { entered = state.IsPointerInside(window) })
	}
	h.takePublished()

	h.pump(func(manager *platform.WindowManager) { manager.SetCursorPosition(window, position) })

	// Windows can still deliver the move inside after the cursor moved on,
	// as the user's, and the move to position after it. So the pointer is
	// waited for at position.
	logged := h.takeLogged()
	var pointer platform.Point
	readPointer := func(state *input.State) { pointer = state.PointerPosition(window) }
	h.readInputState(readPointer)
	for deadline := time.Now().Add(2 * time.Second); len(logged) == 0 && pointer != position && time.Now().Before(deadline); {
		h.pump(nil)
		h.readInputState(readPointer)
	}
	placed := pointer == position
	if len(logged) == 0 && !placed {
		t.Errorf("the pointer is at %v after the cursor moved to %v, want there", pointer, position)
	}
	if len(logged) > 0 && placed {
		t.Errorf("the pointer was placed at %v although moving the cursor logged %v", position, logged)
	}
	for _, err := range logged {
		if !errors.Is(err, host.ErrCursorPositionUnsupported) {
			t.Errorf("moving the cursor logged %v, want the system's refusal, %v", err, host.ErrCursorPositionUnsupported)
		}
	}
}

func TestEachFrameClearsAShownWindowToThePassColor(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()

	for range 30 {
		h.drawFrame(window, func(event gfx.DrawEvent, device gfx.Device) {
			clearFramebuffer(t, event, device, window, gfx.Color{R: 1, B: 1, A: 1})
		})
	}
}

func TestAFramesSubmitIsSeenFinishedByALaterPoll(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	// The software renderer finishes a submit at once, which a coarse clock
	// takes no time.
	h.skipOnSoftware()
	window := h.openShownWindow()

	var latency time.Duration
	for frame := 0; frame < 10 && latency == 0; frame++ {
		h.drawFrame(window, func(event gfx.DrawEvent, device gfx.Device) {
			latency = event.GPULatency
			clearFramebuffer(t, event, device, window, gfx.Color{A: 1})
		})
	}
	if latency <= 0 {
		t.Error("no DrawEvent in 10 frames carried a GPU latency, want a frame's submit seen finished")
	}
}

func TestTheSoftwareAdapterClearsAWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)
	window := h.openShownWindow()

	for range 3 {
		h.drawFrame(window, func(event gfx.DrawEvent, device gfx.Device) {
			clearFramebuffer(t, event, device, window, gfx.Color{G: 1, A: 1})
		})
	}
}

func TestEachCaptureHoldsTheColourItsFrameClearedTo(t *testing.T) {
	for _, adapter := range []struct {
		name   string
		config *gfx.Config
	}{{"default", nil}, {"software", &gfx.Config{ForceFallbackAdapter: true}}} {
		t.Run(adapter.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(adapter.config, nil)
			window := h.openShownWindow()
			var framebuffer platform.Size
			h.pump(func(manager *platform.WindowManager) { framebuffer = manager.FramebufferSize(window) })

			for _, want := range []color.NRGBA{{R: 0xFF, A: 0xFF}, {B: 0xFF, A: 0xFF}} {
				picture := h.capture(window, gfx.Color{R: float64(want.R) / 0xFF, B: float64(want.B) / 0xFF, A: 1})
				if size := picture.Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
					t.Errorf("the capture is %v, want the window's framebuffer, %v", size, framebuffer)
				}
				for y := range picture.Bounds().Dy() {
					for x := range picture.Bounds().Dx() {
						if got := picture.NRGBAAt(x, y); got != want {
							t.Fatalf("the capture's pixel at %d,%d is %v, want %v", x, y, got, want)
						}
					}
				}
			}
			for range 3 {
				h.drawFrame(window, func(event gfx.DrawEvent, device gfx.Device) {
					clearFramebuffer(t, event, device, window, gfx.Color{G: 1, A: 1})
				})
			}
		})
	}
}

func TestAStandaloneEncoderFinishesAndSubmits(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{Label: "standalone"})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		buffer, err := encoder.Finish()
		if err != nil {
			t.Errorf("Finish answered %v", err)
			return
		}
		if err := device.Submit(buffer); err != nil {
			t.Errorf("Submit answered %v", err)
		}
	})
}

func TestARenderPassOnAViewHoldingNothingFailsFinish(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore,
		}}}).End()
		if buffer, err := encoder.Finish(); err == nil {
			buffer.Release()
			t.Error("Finish answered no error for a pass on the zero view")
		}
	})
}

func TestBytesWrittenToABufferAreReadBackThroughItsMap(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	written := []byte("sixteen bytes in")
	var buffer gfx.Buffer
	h.readDevice(func(device gfx.Device) { buffer = mapWrittenBuffer(t, device, written) })
	if read := h.readBack(buffer, uint64(len(written))); !bytes.Equal(read, written) {
		t.Errorf("the map read %q, want %q", read, written)
	}
}

func TestAReleasedBuffersIndexHoldsTheNextBuffer(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	written := []byte("the second write")
	var released, buffer gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		released = mapWrittenBuffer(t, device, []byte("the first write!"))
		device.ReleaseBuffer(released)
		buffer = mapWrittenBuffer(t, device, written)
	})
	if buffer.Index() != released.Index() {
		t.Fatalf("the second buffer is at %d, want the released one's %d", buffer.Index(), released.Index())
	}
	if read := h.readBack(buffer, uint64(len(written))); !bytes.Equal(read, written) {
		t.Errorf("the map read %q, want %q", read, written)
	}
}

func TestATextureWrittenAndClearedThroughItsViewSubmits(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		texture := createTexture(t, device, 4)
		if err := writeWholeTexture(device, texture, 4); err != nil {
			t.Errorf("WriteTexture answered %v", err)
		}
		view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
		if err != nil {
			t.Errorf("CreateTextureView answered %v", err)
			return
		}
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			View: view, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore,
		}}}).End()
		buffer, err := encoder.Finish()
		if err != nil {
			t.Errorf("Finish answered %v", err)
			return
		}
		if err := device.Submit(buffer); err != nil {
			t.Errorf("Submit answered %v", err)
		}
		device.ReleaseTextureView(view)
		device.ReleaseTexture(texture)
	})
}

func TestAReleasedTexturesIndexHoldsTheNextTexture(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		released := createTexture(t, device, 4)
		device.ReleaseTexture(released)
		texture := createTexture(t, device, 8)
		if texture.Index() != released.Index() {
			t.Errorf("the second texture is at %d, want the released one's %d", texture.Index(), released.Index())
			return
		}
		if err := writeWholeTexture(device, texture, 8); err != nil {
			t.Errorf("writing the whole second texture answered %v", err)
		}
	})
}

func TestASamplerIsCreatedAsDescribed(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		linear := gfx.SamplerDescriptor{
			MagFilter: gfx.FilterModeLinear, MinFilter: gfx.FilterModeLinear, MipmapFilter: gfx.FilterModeLinear,
			Anisotropy: 16,
		}
		sampler, err := device.CreateSampler(linear)
		if err != nil {
			t.Errorf("CreateSampler answered %v for an anisotropic linear sampler", err)
		} else {
			device.ReleaseSampler(sampler)
		}
		nearest := linear
		nearest.MagFilter = gfx.FilterModeNearest
		if _, err := device.CreateSampler(nearest); err == nil {
			t.Error("CreateSampler answered no error for an anisotropic sampler magnifying the nearest texel, which WebGPU forbids")
		}
	})
}

func TestAShaderModuleIsCreatedFromValidWGSL(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: sampledWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v for valid WGSL", err)
			return
		}
		device.ReleaseShaderModule(module)
	})
}

func TestInvalidWGSLAnswersAnErrorNamingTheProblem(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		_, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: "fn value() -> f32 { return undeclared; }"})
		if err == nil || !strings.Contains(err.Error(), "undeclared") {
			t.Errorf("CreateShaderModule answered %v for WGSL returning an undeclared identifier, not an error naming it", err)
		}
	})
}

func TestABindGroupIsCreatedOverItsLayoutAndThePipelineLayoutHoldingIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		layout, err := device.CreateBindGroupLayout(sampledLayout)
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
			return
		}
		defer device.ReleaseBindGroupLayout(layout)
		pipelineLayout, err := device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: []gfx.BindGroupLayout{layout}})
		if err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		} else {
			device.ReleasePipelineLayout(pipelineLayout)
		}
		entries, release := createSampledResources(t, device)
		defer release()
		group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries})
		if err != nil {
			t.Errorf("CreateBindGroup answered %v for the resources its layout describes", err)
		} else {
			device.ReleaseBindGroup(group)
		}
	})
}

func TestABufferBoundWithoutTheUsageItsLayoutNeedsAnswersAnError(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		layout, err := device.CreateBindGroupLayout(sampledLayout)
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
			return
		}
		defer device.ReleaseBindGroupLayout(layout)
		entries, release := createSampledResources(t, device)
		defer release()
		storage, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagStorage})
		if err != nil {
			t.Errorf("CreateBuffer answered %v", err)
			return
		}
		defer device.ReleaseBuffer(storage)
		entries[0].Buffer = storage
		if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries}); err == nil {
			t.Error("CreateBindGroup answered no error for a storage buffer bound where its layout holds a uniform buffer")
		}
	})
}

func TestATriangleIsDrawnIntoAShownWindow(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)
	window := h.openShownWindow()
	var pipeline gfx.RenderPipeline
	h.readDevice(func(device gfx.Device) {
		pipeline = createRenderPipeline(t, device, triangleWGSL, []gfx.BindGroupLayout{}, nil, gfx.TextureFormatBGRA8Unorm, nil)
	})

	for range 30 {
		h.drawFrame(window, func(event gfx.DrawEvent, device gfx.Device) {
			view := device.Framebuffer(event.Frame, window)
			encoder, err := device.Encoder(event.Frame, 0, "")
			if err != nil {
				t.Errorf("Encoder answered %v", err)
				return
			}
			pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
				View: view, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: gfx.Color{A: 1},
			}}})
			pass.SetPipeline(pipeline)
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
			pass.End()
		})
	}
}

func TestEachDrawSamplesATextureAsWritten(t *testing.T) {
	draws := map[string]func(pass gfx.RenderPassEncoder, indirect gfx.Buffer){
		"Draw": func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		},
		"DrawIndexed": func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
			pass.DrawIndexed(gfx.DrawIndexedArgs{IndexCount: 3, InstanceCount: 1})
		},
		"DrawIndirect":             func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.DrawIndirect(indirect, 0) },
		"DrawIndexedIndirect":      func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.DrawIndexedIndirect(indirect, 16) },
		"MultiDrawIndirect":        func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.MultiDrawIndirect(indirect, 0, 1) },
		"MultiDrawIndexedIndirect": func(pass gfx.RenderPassEncoder, indirect gfx.Buffer) { pass.MultiDrawIndexedIndirect(indirect, 16, 1) },
	}
	for name, draw := range draws {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = drawSampledTexture(t, device, false, draw) })
			checkTexture(h, readback, sampledTexels)
		})
	}
}

func TestATextureDrawnIntoIsSampledAsDrawnByTheNextPass(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	var readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		drawn := createTexture(t, device, sampledSide)
		target := createTexture(t, device, sampledSide)
		coverTarget(t, device, encoder, false, createSampledTexture(t, device), drawn, func(pass gfx.RenderPassEncoder) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		})
		coverTarget(t, device, encoder, false, drawn, target, func(pass gfx.RenderPassEncoder) {
			pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		})
		readback = readTexture(t, device, encoder, target)
	})
	checkTexture(h, readback, sampledTexels)
}

func TestEachDispatchWritesABufferReadBackThroughACopy(t *testing.T) {
	dispatches := map[string]func(pass gfx.ComputePassEncoder, indirect gfx.Buffer){
		"Dispatch":         func(pass gfx.ComputePassEncoder, _ gfx.Buffer) { pass.Dispatch(2, 1, 1) },
		"DispatchIndirect": func(pass gfx.ComputePassEncoder, indirect gfx.Buffer) { pass.DispatchIndirect(indirect, 0) },
	}
	for name, dispatch := range dispatches {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = dispatchSquares(t, device, false, dispatch) })
			checkSquares(h, readback)
		})
	}
}

func TestEachCopyIntoATextureReadsBackTheTexelsCopied(t *testing.T) {
	copies := map[string]func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture){
		"CopyBufferToTexture": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture) {
			rows := make([]byte, 256*sampledSide)
			for row := range sampledSide {
				copy(rows[256*row:], sampledTexels[4*sampledSide*row:4*sampledSide*(row+1)])
			}
			source := createWrittenBuffer(t, device, gfx.BufferUsageFlagCopySrc, rows)
			encoder.CopyBufferToTexture(source, destination, []gfx.BufferTextureCopy{{
				BufferLayout: gfx.ImageDataLayout{BytesPerRow: 256, RowsPerImage: sampledSide},
				TextureBase:  gfx.ImageCopyTexture{Texture: destination},
				Size:         sampledSize,
			}})
		},
		"CopyTextureToTexture": func(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, destination gfx.Texture) {
			source := createSampledTexture(t, device)
			encoder.CopyTextureToTexture(source, destination, []gfx.TextureCopy{{
				Source: gfx.ImageCopyTexture{Texture: source}, Destination: gfx.ImageCopyTexture{Texture: destination}, Size: sampledSize,
			}})
		},
	}
	for name, copyInto := range copies {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) {
				destination := createTexture(t, device, sampledSide)
				encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
				if err != nil {
					t.Errorf("CreateCommandEncoder answered %v", err)
					return
				}
				copyInto(t, device, encoder, destination)
				readback = readTexture(t, device, encoder, destination)
			})
			checkTexture(h, readback, sampledTexels)
		})
	}
}

func TestAClearedRangeOfABufferReadsBackAsZeroes(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	var readback gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		cleared := createWrittenBuffer(t, device, gfx.BufferUsageFlagCopySrc, []byte("sixteen bytes in"))
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		encoder.ClearBuffer(cleared, 4, 8)
		readback = readBuffer(t, device, encoder, cleared, 16)
	})
	if read, want := h.readBack(readback, 16), []byte("sixt\x00\x00\x00\x00\x00\x00\x00\x00s in"); !bytes.Equal(read, want) {
		t.Errorf("the buffer read %q, want %q", read, want)
	}
}

func TestEachPassStateReachesTheDrawAfterIt(t *testing.T) {
	whiteTexel := []byte{255, 255, 255, 255}
	equalStencilFace := gfx.StencilFaceState{Compare: gfx.CompareFunctionEqual}
	states := map[string]struct {
		blend                       gfx.BlendState
		depthStencil                gfx.DepthStencilState
		set                         func(pass gfx.RenderPassEncoder)
		paintedTexel                []byte
		paintedWidth, paintedHeight int
	}{
		"SetViewport": {
			set: func(pass gfx.RenderPassEncoder) {
				pass.SetViewport(gfx.Viewport{Width: 2, Height: sampledSide, MaxDepth: 1})
			},
			paintedTexel: whiteTexel, paintedWidth: 2, paintedHeight: sampledSide,
		},
		"SetScissorRect": {
			set:          func(pass gfx.RenderPassEncoder) { pass.SetScissorRect(gfx.ScissorRect{Width: sampledSide, Height: 2}) },
			paintedTexel: whiteTexel, paintedWidth: sampledSide, paintedHeight: 2,
		},
		"SetBlendConstant": {
			blend: gfx.BlendState{
				Color: gfx.BlendComponent{SrcFactor: gfx.BlendFactorConstant, DstFactor: gfx.BlendFactorZero, Operation: gfx.BlendOperationAdd},
				Alpha: gfx.BlendComponent{SrcFactor: gfx.BlendFactorOne, DstFactor: gfx.BlendFactorZero, Operation: gfx.BlendOperationAdd},
			},
			set:          func(pass gfx.RenderPassEncoder) { pass.SetBlendConstant(gfx.Color{R: 0.2, G: 0.4, B: 0.6, A: 1}) },
			paintedTexel: []byte{51, 102, 153, 255}, paintedWidth: sampledSide, paintedHeight: sampledSide,
		},
		"SetStencilReference": {
			depthStencil: gfx.DepthStencilState{
				Format: gfx.TextureFormatDepth24PlusStencil8, DepthCompare: gfx.CompareFunctionAlways,
				StencilFront: equalStencilFace, StencilBack: equalStencilFace, StencilReadMask: 0xff,
			},
			set:          func(pass gfx.RenderPassEncoder) { pass.SetStencilReference(clearedStencil) },
			paintedTexel: whiteTexel, paintedWidth: sampledSide, paintedHeight: sampledSide,
		},
	}
	for name, state := range states {
		t.Run(name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			var readback gfx.Buffer
			h.readDevice(func(device gfx.Device) { readback = paintTarget(t, device, state.blend, state.depthStencil, state.set) })
			texels := make([]byte, 4*sampledSide*sampledSide)
			for y := range state.paintedHeight {
				for x := range state.paintedWidth {
					copy(texels[4*(sampledSide*y+x):], state.paintedTexel)
				}
			}
			checkTexture(h, readback, texels)
		})
	}
}

func TestAPipelineOfAZeroLayoutRunsOverTheLayoutsReflected(t *testing.T) {
	t.Run("render", func(t *testing.T) {
		h := newHarness(t)
		h.mustSpawn(nil, nil)

		var readback gfx.Buffer
		h.readDevice(func(device gfx.Device) {
			readback = drawSampledTexture(t, device, true, func(pass gfx.RenderPassEncoder, _ gfx.Buffer) {
				pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
			})
		})
		checkTexture(h, readback, sampledTexels)
	})
	t.Run("compute", func(t *testing.T) {
		h := newHarness(t)
		h.mustSpawn(nil, nil)

		var readback gfx.Buffer
		h.readDevice(func(device gfx.Device) {
			readback = dispatchSquares(t, device, true, func(pass gfx.ComputePassEncoder, _ gfx.Buffer) { pass.Dispatch(2, 1, 1) })
		})
		checkSquares(h, readback)
	})
}

func TestAnF32TextureIsReflectedFilterableOnlyWhenSampled(t *testing.T) {
	for entryPoint, sampled := range map[string]bool{"load": false, "sample": true} {
		t.Run(entryPoint, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			h.readDevice(func(device gfx.Device) {
				module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: pickingWGSL})
				if err != nil {
					t.Errorf("CreateShaderModule answered %v", err)
				}
				pipeline, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, EntryPoint: entryPoint})
				if err != nil {
					t.Errorf("CreateComputePipeline answered %v", err)
				}
				texture, err := device.CreateTexture(gfx.TextureDescriptor{
					Size:   gfx.Extent3D{Width: 1, Height: 1, DepthOrArrayLayers: 1},
					Format: gfx.TextureFormatR32Float,
					Usage:  gfx.TextureUsageFlagTextureBinding,
				})
				if err != nil {
					t.Errorf("CreateTexture answered %v", err)
				}
				view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
				if err != nil {
					t.Errorf("CreateTextureView answered %v", err)
				}
				picked, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 4, Usage: gfx.BufferUsageFlagStorage})
				if err != nil {
					t.Errorf("CreateBuffer answered %v", err)
				}
				entries := []gfx.BindGroupEntry{{Binding: 0, TextureView: view}, {Binding: 1, Buffer: picked}}
				if sampled {
					sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
					if err != nil {
						t.Errorf("CreateSampler answered %v", err)
					}
					entries = append(entries, gfx.BindGroupEntry{Binding: 2, Sampler: sampler})
				}
				_, err = device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: device.ComputePipelineBindGroupLayout(pipeline, 0), Entries: entries})
				switch {
				case sampled && (err == nil || !strings.Contains(err.Error(), "Float32Filterable")):
					t.Errorf("CreateBindGroup answered %v for an R32Float view, which a filterable layout refuses without Float32Filterable", err)
				case !sampled && err != nil:
					t.Errorf("CreateBindGroup answered %v for an R32Float view, which an unfilterable layout takes", err)
				}
			})
		})
	}
}

func TestEachBindingIsReflectedAsTheEntryWebGPUsAutoLayoutHolds(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: bindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		pipeline, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, EntryPoint: "mix"})
		if err != nil {
			t.Errorf("CreateComputePipeline answered %v", err)
		}
		createView := func(format gfx.TextureFormat, usage gfx.TextureUsageFlags) gfx.TextureView {
			texture, err := device.CreateTexture(gfx.TextureDescriptor{Size: gfx.Extent3D{Width: 1, Height: 1, DepthOrArrayLayers: 1}, Format: format, Usage: usage})
			if err != nil {
				t.Errorf("CreateTexture answered %v for %v", err, format)
			}
			view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
			if err != nil {
				t.Errorf("CreateTextureView answered %v for %v", err, format)
			}
			return view
		}
		comparing, err := device.CreateSampler(gfx.SamplerDescriptor{Compare: gfx.CompareFunctionLess})
		if err != nil {
			t.Errorf("CreateSampler answered %v", err)
		}
		skipped := createBindGroup(t, device, nil, nil)
		used := createBindGroup(t, device, bindingsLayout, []gfx.BindGroupEntry{
			{Binding: 0, Buffer: createWrittenBuffer(t, device, gfx.BufferUsageFlagUniform, []float32{2, 0, 0, 0})},
			{Binding: 1, Buffer: createWrittenBuffer(t, device, gfx.BufferUsageFlagStorage, []float32{3})},
			{Binding: 2, Buffer: createWrittenBuffer(t, device, gfx.BufferUsageFlagStorage, []float32{0})},
			{Binding: 3, TextureView: createView(gfx.TextureFormatDepth32Float, gfx.TextureUsageFlagTextureBinding)},
			{Binding: 4, Sampler: comparing},
			{Binding: 5, TextureView: createView(gfx.TextureFormatR32Float, gfx.TextureUsageFlagStorageBinding)},
		})

		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
		pass.SetPipeline(pipeline)
		pass.SetBindGroup(0, skipped, nil)
		pass.SetBindGroup(1, used, nil)
		pass.Dispatch(1, 1, 1)
		pass.End()
		if _, err := encoder.Finish(); err != nil {
			t.Errorf("Finish answered %v for a dispatch whose groups are of an empty layout and of bindingsLayout", err)
		}
	})
}

func TestEveryBindingAModuleDeclaresIsAnsweredByNameWithTheEntryPointsThatUseIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: namedBindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}

		bindings, err := device.ShaderModuleBindings(module)

		if err != nil {
			t.Errorf("ShaderModuleBindings answered %v", err)
		}
		if !reflect.DeepEqual(bindings, namedBindings) {
			t.Errorf("the bindings are\n%+v\nwant\n%+v", bindings, namedBindings)
		}
		bindings[0].Type.Members[0].Name = "changed"
		bindings[1].Type.Members[1].Type.Element.Size = 7
		bindings[0].EntryPoints[0] = "changed"
		if again, _ := device.ShaderModuleBindings(module); !reflect.DeepEqual(again, namedBindings) {
			t.Errorf("after the first answer's slices changed, the bindings are\n%+v\nwant\n%+v", again, namedBindings)
		}
	})
}

func TestABindingsTypeIsDescribedToItsEveryMemberAndElement(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: nestedTypesWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}

		bindings, err := device.ShaderModuleBindings(module)

		if err != nil {
			t.Errorf("ShaderModuleBindings answered %v", err)
		}
		if len(bindings) != 2 {
			t.Fatalf("the bindings are %+v, want rows and scene", bindings)
		}
		if !reflect.DeepEqual(bindings[0].Type, rowsType) {
			t.Errorf("rows' type is\n%+v\nwant\n%+v", bindings[0].Type, rowsType)
		}
		if !reflect.DeepEqual(bindings[1].Type, sceneType) {
			t.Errorf("scene's type is\n%+v\nwant\n%+v", bindings[1].Type, sceneType)
		}
	})
}

func TestEveryEntryPointAModuleDeclaresIsAnsweredWithItsStage(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: namedBindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}

		entryPoints, err := device.ShaderModuleEntryPoints(module)

		want := []gfx.ShaderEntryPoint{
			{Name: "vs", Stage: gfx.ShaderStageFlagVertex},
			{Name: "fs", Stage: gfx.ShaderStageFlagFragment},
			{Name: "tally", Stage: gfx.ShaderStageFlagCompute},
		}
		if err != nil || !reflect.DeepEqual(entryPoints, want) {
			t.Errorf("ShaderModuleEntryPoints answered %+v, %v, want %+v", entryPoints, err, want)
		}
	})
}

func TestAVertexEntryPointsInputsAreAnsweredByNameOrAsTheOnlyOne(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(&gfx.Config{ForceFallbackAdapter: true}, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: vertexInputsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		want := []gfx.VertexInput{
			{Location: 0, Type: gfx.ScalarTypeFloat32, Components: 2},
			{Location: 1, Type: gfx.ScalarTypeFloat32, Components: 1},
			{Location: 2, Type: gfx.ScalarTypeSint32, Components: 1},
		}

		for _, entryPoint := range []string{"corner", ""} {
			inputs, err := device.ShaderModuleVertexInputs(module, entryPoint)
			if err != nil || !reflect.DeepEqual(inputs, want) {
				t.Errorf("ShaderModuleVertexInputs(%q) answered %+v, %v, want %+v", entryPoint, inputs, err, want)
			}
		}
		if _, err := device.ShaderModuleVertexInputs(module, "paint"); err == nil {
			t.Error("ShaderModuleVertexInputs answered no error for the fragment entry point paint")
		}
	})
}

func TestABindingBothStagesUseIsVisibleToBoth(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		pipeline := createRenderPipeline(t, device, sharedWGSL, nil, nil, gfx.TextureFormatRGBA8Unorm, nil)
		group := createBindGroup(t, device, []gfx.BindGroupLayoutEntry{{
			Binding:    0,
			Visibility: gfx.ShaderStageFlagVertex | gfx.ShaderStageFlagFragment,
			Buffer:     gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16},
		}}, []gfx.BindGroupEntry{{Binding: 0, Buffer: createWrittenBuffer(t, device, gfx.BufferUsageFlagUniform, []float32{1, 0.5, 0, 1})}})
		target, err := device.CreateTextureView(createTexture(t, device, 1), gfx.TextureViewDescriptor{})
		if err != nil {
			t.Errorf("CreateTextureView answered %v", err)
		}

		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
			View: target, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore,
		}}})
		pass.SetPipeline(pipeline)
		pass.SetBindGroup(0, group, nil)
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
		pass.End()
		if _, err := encoder.Finish(); err != nil {
			t.Errorf("Finish answered %v for a draw whose group is visible to the vertex and fragment stages", err)
		}
	})
}

func TestAnEmptyEntryPointIsTheModulesOneOfItsStage(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		triangle, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: triangleWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		_, err = device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
			Vertex: gfx.VertexState{Module: triangle},
			Fragment: gfx.FragmentState{Module: triangle, Targets: []gfx.ColorTargetState{{
				Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
			}}},
		})
		if err != nil {
			t.Errorf("CreateRenderPipeline answered %v for empty entry points of a module of one vertex and one fragment entry point", err)
		}
		squares, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: squaresWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: squares}); err != nil {
			t.Errorf("CreateComputePipeline answered %v for an empty entry point of a module of one compute entry point", err)
		}
	})
}

func TestAPipelinesVertexBuffersAreCheckedAgainstTheInputsReflected(t *testing.T) {
	position := gfx.VertexAttribute{Format: gfx.VertexFormatFloat32x2, ShaderLocation: 0}
	shade := gfx.VertexAttribute{Format: gfx.VertexFormatFloat32, Offset: 8, ShaderLocation: 1}
	layer := gfx.VertexAttribute{Format: gfx.VertexFormatSint32, Offset: 12, ShaderLocation: 2}
	tests := map[string]struct {
		attributes []gfx.VertexAttribute
		// named is what the error names, empty when there is none.
		named string
	}{
		"every input fed":                 {[]gfx.VertexAttribute{position, shade, layer}, ""},
		"a member's vector unfed":         {[]gfx.VertexAttribute{shade, layer}, "location 0 feeds the shader's input vec2<f32>"},
		"a member's scalar unfed":         {[]gfx.VertexAttribute{position, layer}, "location 1 feeds the shader's input f32"},
		"an argument's integer fed float": {[]gfx.VertexAttribute{position, shade, {Format: gfx.VertexFormatFloat32, Offset: 12, ShaderLocation: 2}}, "cannot feed the shader's input i32"},
	}
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: vertexInputsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
			return
		}
		defer device.ReleaseShaderModule(module)
		for name, test := range tests {
			pipeline, err := device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
				Vertex: gfx.VertexState{Module: module, Buffers: []gfx.VertexBufferLayout{{ArrayStride: 16, Attributes: test.attributes}}},
				Fragment: gfx.FragmentState{Module: module, Targets: []gfx.ColorTargetState{{
					Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
				}}},
			})
			switch {
			case test.named == "" && err != nil:
				t.Errorf("%s: CreateRenderPipeline answered %v", name, err)
			case test.named != "" && (!errors.Is(err, gfx.ErrVertexMismatch) || !strings.Contains(err.Error(), test.named)):
				t.Errorf("%s: CreateRenderPipeline answered %v, want ErrVertexMismatch naming %q", name, err, test.named)
			}
			if err == nil {
				device.ReleaseRenderPipeline(pipeline)
			}
		}
	})
}

func TestAPassCommandOnAHandleHoldingNothingFailsFinishNamingIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
		if err != nil {
			t.Errorf("CreateCommandEncoder answered %v", err)
			return
		}
		pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
		pass.SetPipeline(gfx.ComputePipeline{})
		pass.Dispatch(1, 1, 1)
		pass.End()
		buffer, err := encoder.Finish()
		if err == nil {
			buffer.Release()
		}
		if err == nil || !strings.Contains(err.Error(), "holds no compute pipeline") {
			t.Errorf("Finish answered %v for a dispatch on the zero pipeline, not an error naming it", err)
		}
	})
}

func TestADeviceLossIsGfxsAndAnotherErrorIsAnsweredAsItIs(t *testing.T) {
	loss := fmt.Errorf("wgpu: submit failed: %w", wgpu.ErrDeviceLost)
	if err := gogpu.MarkDeviceLoss(loss); !errors.Is(err, gfx.ErrDeviceLost) || !errors.Is(err, loss) {
		t.Errorf("%v is answered as %v, not as gfx's ErrDeviceLost wrapping it", loss, err)
	}
	for _, other := range []error{nil, wgpu.ErrSurfaceLost, errors.New("gogpu: not a loss")} {
		if err := gogpu.MarkDeviceLoss(other); err != other {
			t.Errorf("%v is answered as %v, not as it is", other, err)
		}
	}
}

// deviceLossesAtFrame are device losses a frame's acquire or present answers:
// wgpu's, and one gogpu escalated from a surface's loss, which also wraps
// wgpu's lost surface.
var deviceLossesAtFrame = []error{
	fmt.Errorf("wgpu: present failed: %w", wgpu.ErrDeviceLost),
	fmt.Errorf("gogpu: GPU device lost: %w: surface could not be recovered after 3 attempts: %w", wgpu.ErrDeviceLost, wgpu.ErrSurfaceLost),
}

func TestAnOutdatedOrLostSurfaceAtPresentIsAStatusAndAnotherErrorIsAnswered(t *testing.T) {
	other := errors.New("gogpu: not a surface's")
	for _, test := range []struct {
		err    error
		status gfx.PresentStatus
	}{
		{nil, gfx.PresentStatusPresented},
		{fmt.Errorf("gogpu: presenting: %w", wgpu.ErrSurfaceOutdated), gfx.PresentStatusOutdated},
		{fmt.Errorf("gogpu: presenting: %w", wgpu.ErrSurfaceLost), gfx.PresentStatusLost},
	} {
		if status, err := gogpu.MapPresentError(test.err); status != test.status || err != nil {
			t.Errorf("%v is answered as %v and %v, want %v and no error", test.err, status, err, test.status)
		}
	}
	for _, loss := range deviceLossesAtFrame {
		if _, err := gogpu.MapPresentError(loss); !errors.Is(err, gfx.ErrDeviceLost) || !errors.Is(err, loss) {
			t.Errorf("%v is answered as %v, not as gfx's ErrDeviceLost wrapping it", loss, err)
		}
	}
	if _, err := gogpu.MapPresentError(other); err != other {
		t.Errorf("%v is answered as %v, not as it is", other, err)
	}
}

func TestAnOutdatedLostOrLateSurfaceAtAcquireIsAStatusAndAnotherErrorIsAnswered(t *testing.T) {
	other := errors.New("gogpu: not a surface's")
	for _, test := range []struct {
		err    error
		status gfx.AcquireStatus
	}{
		{fmt.Errorf("gogpu: acquiring: %w", wgpu.ErrSurfaceOutdated), gfx.AcquireStatusOutdated},
		{fmt.Errorf("gogpu: acquiring: %w", wgpu.ErrSurfaceLost), gfx.AcquireStatusLost},
		{fmt.Errorf("gogpu: acquiring: %w", wgpu.ErrTimeout), gfx.AcquireStatusTimeout},
	} {
		if status, err := gogpu.MapAcquireError(test.err); status != test.status || err != nil {
			t.Errorf("%v is answered as %v and %v, want %v and no error", test.err, status, err, test.status)
		}
	}
	for _, loss := range deviceLossesAtFrame {
		if _, err := gogpu.MapAcquireError(loss); !errors.Is(err, gfx.ErrDeviceLost) || !errors.Is(err, loss) {
			t.Errorf("%v is answered as %v, not as gfx's ErrDeviceLost wrapping it", loss, err)
		}
	}
	if _, err := gogpu.MapAcquireError(other); err != other {
		t.Errorf("%v is answered as %v, not as it is", other, err)
	}
}

// triangleWGSL draws an orange triangle over a black window, from its vertex
// indices alone.
const triangleWGSL = `
@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(0, 0.8), vec2f(-0.8, -0.8), vec2f(0.8, -0.8));
	return vec4f(corners[index], 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1, 0.5, 0, 1);
}
`

// coveringWGSL covers a 4-texel square target with the texel of binding 1
// that binding 2 samples at each pixel's center, from a vertex buffer of
// corners, as sampledLayout lays them out.
const coveringWGSL = `
@group(0) @binding(1) var picture: texture_2d<f32>;
@group(0) @binding(2) var picker: sampler;

@vertex
fn corner(@location(0) position: vec2f) -> @builtin(position) vec4f {
	return vec4f(position, 0, 1);
}

@fragment
fn paint(@builtin(position) position: vec4f) -> @location(0) vec4f {
	return textureSample(picture, picker, position.xy / 4);
}
`

// paintingWGSL paints white over every pixel of its target.
const paintingWGSL = `
@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
	return vec4f(corners[index], 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1);
}
`

// pickingWGSL picks a texel of binding 0 into binding 1: load loads it,
// and sample samples it with binding 2 through a function.
const pickingWGSL = `
@group(0) @binding(0) var picture: texture_2d<f32>;
@group(0) @binding(1) var<storage, read_write> picked: f32;
@group(0) @binding(2) var picker: sampler;

fn pick(image: texture_2d<f32>, picking: sampler) -> f32 {
	return textureSampleLevel(image, picking, vec2f(0), 0).r;
}

@compute @workgroup_size(1)
fn load() {
	picked = textureLoad(picture, vec2u(0), 0).r;
}

@compute @workgroup_size(1)
fn sample() {
	picked = pick(picture, picker);
}
`

// bindingsWGSL uses a binding of each kind WebGPU's "auto" layout tells
// apart, all in group 1, group 0 skipped.
const bindingsWGSL = `
@group(1) @binding(0) var<uniform> scale: vec4f;
@group(1) @binding(1) var<storage, read> source: array<f32>;
@group(1) @binding(2) var<storage, read_write> destination: array<f32>;
@group(1) @binding(3) var depth: texture_depth_2d;
@group(1) @binding(4) var comparing: sampler_comparison;
@group(1) @binding(5) var written: texture_storage_2d<r32float, write>;

@compute @workgroup_size(1)
fn mix() {
	let compared = textureSampleCompareLevel(depth, comparing, vec2f(0.5), 0.5);
	destination[0] = source[0] * scale.x + compared;
	textureStore(written, vec2u(0), vec4f(compared));
}
`

// bindingsLayout is the layout WebGPU's "auto" builds of bindingsWGSL's
// group 1, each binding at its type's minimum size.
var bindingsLayout = []gfx.BindGroupLayoutEntry{
	{Binding: 0, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16}},
	{Binding: 1, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeReadOnlyStorage, MinBindingSize: 4}},
	{Binding: 2, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage, MinBindingSize: 4}},
	{Binding: 3, Visibility: gfx.ShaderStageFlagCompute, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeDepth, ViewDimension: gfx.TextureViewDimension2D}},
	{Binding: 4, Visibility: gfx.ShaderStageFlagCompute, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeComparison}},
	{Binding: 5, Visibility: gfx.ShaderStageFlagCompute, StorageTexture: gfx.StorageTextureBindingLayout{
		Access: gfx.StorageTextureAccessWriteOnly, Format: gfx.TextureFormatR32Float, ViewDimension: gfx.TextureViewDimension2D,
	}},
}

// namedBindingsWGSL declares a binding of each kind and view dimension,
// several used by no entry point, and a uniform block its fragment entry
// point uses only through the function it calls.
const namedBindingsWGSL = `
struct Camera {
	viewProjection: mat4x4f,
	position: vec3f,
	exposure: f32,
}

struct Lights {
	count: u32,
	colors: array<vec4f>,
}

@group(0) @binding(0) var<uniform> camera: Camera;
@group(0) @binding(1) var<storage, read> lights: Lights;
@group(0) @binding(2) var<storage, read_write> counts: array<u32>;
@group(1) @binding(0) var line: texture_1d<f32>;
@group(1) @binding(1) var picture: texture_2d<f32>;
@group(1) @binding(2) var layers: texture_2d_array<i32>;
@group(1) @binding(3) var sky: texture_cube<f32>;
@group(1) @binding(4) var skies: texture_cube_array<f32>;
@group(1) @binding(5) var volume: texture_3d<u32>;
@group(1) @binding(6) var samples: texture_multisampled_2d<f32>;
@group(1) @binding(7) var shadow: texture_depth_2d;
@group(1) @binding(8) var filtering: sampler;
@group(1) @binding(9) var comparing: sampler_comparison;
@group(2) @binding(0) var written: texture_storage_2d<rgba8unorm, write>;

fn expose(color: vec4f) -> vec4f {
	return color * camera.exposure;
}

@vertex
fn vs(@location(0) position: vec3f) -> @builtin(position) vec4f {
	return camera.viewProjection * vec4f(position, 1);
}

@fragment
fn fs() -> @location(0) vec4f {
	let lit = textureSampleCompare(shadow, comparing, vec2f(0.5), 0.5);
	return expose(textureSample(picture, filtering, vec2f(0.5)) * lit);
}

@compute @workgroup_size(1)
fn tally() {
	counts[0] = lights.count + u32(textureLoad(layers, vec2u(0), 0, 0).r);
	textureStore(written, vec2u(0), lights.colors[0]);
}
`

// nestedTypesWGSL binds a runtime-sized array of a struct holding a struct,
// as canvas's rows, and a uniform block of fixed arrays, a light list and a
// skin's joints.
const nestedTypesWGSL = `
struct Argument {
	tint: vec4f,
	strength: f32,
}

struct Row {
	transform: mat3x2f,
	layer: u32,
	argument: Argument,
}

struct Light {
	position: vec3f,
	range: f32,
}

struct Scene {
	lights: array<Light, 16>,
	joints: array<mat4x4f, 64>,
	count: u32,
}

@group(0) @binding(0) var<storage, read> rows: array<Row>;
@group(0) @binding(1) var<uniform> scene: Scene;

@compute @workgroup_size(1)
fn tally() {
	_ = rows[0].argument.strength + scene.lights[0].range + scene.joints[0][0].x + f32(scene.count);
}
`

// argumentType, rowType, lightType, rowsType and sceneType are
// nestedTypesWGSL's types as WGSL lays them out.
var (
	argumentType = gfx.ShaderType{Size: 32, Members: []gfx.ShaderStructMember{
		{Name: "tint", Type: gfx.ShaderType{Size: 16}},
		{Name: "strength", Offset: 16, Type: gfx.ShaderType{Size: 4}},
	}}
	rowType = gfx.ShaderType{Size: 64, Members: []gfx.ShaderStructMember{
		{Name: "transform", Type: gfx.ShaderType{Size: 24}},
		{Name: "layer", Offset: 24, Type: gfx.ShaderType{Size: 4}},
		{Name: "argument", Offset: 32, Type: argumentType},
	}}
	lightType = gfx.ShaderType{Size: 16, Members: []gfx.ShaderStructMember{
		{Name: "position", Type: gfx.ShaderType{Size: 12}},
		{Name: "range", Offset: 12, Type: gfx.ShaderType{Size: 4}},
	}}
	rowsType  = gfx.ShaderType{Size: 64, Element: &rowType, ElementStride: 64}
	sceneType = gfx.ShaderType{Size: 4368, Members: []gfx.ShaderStructMember{
		{Name: "lights", Type: gfx.ShaderType{Size: 256, Element: &lightType, ElementCount: 16, ElementStride: 16}},
		{Name: "joints", Offset: 256, Type: gfx.ShaderType{Size: 4096, Element: &gfx.ShaderType{Size: 64}, ElementCount: 64, ElementStride: 64}},
		{Name: "count", Offset: 4352, Type: gfx.ShaderType{Size: 4}},
	}}
)

// namedBindings are namedBindingsWGSL's bindings as named reflection answers
// them, a buffer's type as WGSL lays it out, a runtime-sized array counting
// one element.
var namedBindings = []gfx.ShaderBinding{
	{
		Name:   "camera",
		Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 80},
		Type: gfx.ShaderType{Size: 80, Members: []gfx.ShaderStructMember{
			{Name: "viewProjection", Offset: 0, Type: gfx.ShaderType{Size: 64}},
			{Name: "position", Offset: 64, Type: gfx.ShaderType{Size: 12}},
			{Name: "exposure", Offset: 76, Type: gfx.ShaderType{Size: 4}},
		}},
		EntryPoints: []string{"vs", "fs"},
	},
	{
		Name:    "lights",
		Binding: 1,
		Buffer:  gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeReadOnlyStorage, MinBindingSize: 32},
		Type: gfx.ShaderType{Size: 32, Members: []gfx.ShaderStructMember{
			{Name: "count", Offset: 0, Type: gfx.ShaderType{Size: 4}},
			{Name: "colors", Offset: 16, Type: gfx.ShaderType{Size: 16, Element: &gfx.ShaderType{Size: 16}, ElementStride: 16}},
		}},
		EntryPoints: []string{"tally"},
	},
	{
		Name:        "counts",
		Binding:     2,
		Buffer:      gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage, MinBindingSize: 4},
		Type:        gfx.ShaderType{Size: 4, Element: &gfx.ShaderType{Size: 4}, ElementStride: 4},
		EntryPoints: []string{"tally"},
	},
	{Name: "line", Group: 1, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension1D}},
	{
		Name:        "picture",
		Group:       1,
		Binding:     1,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension2D},
		EntryPoints: []string{"fs"},
	},
	{
		Name:        "layers",
		Group:       1,
		Binding:     2,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeSint, ViewDimension: gfx.TextureViewDimension2DArray},
		EntryPoints: []string{"tally"},
	},
	{Name: "sky", Group: 1, Binding: 3, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimensionCube}},
	{Name: "skies", Group: 1, Binding: 4, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimensionCubeArray}},
	{Name: "volume", Group: 1, Binding: 5, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeUint, ViewDimension: gfx.TextureViewDimension3D}},
	{
		Name:    "samples",
		Group:   1,
		Binding: 6,
		Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeUnfilterableFloat, ViewDimension: gfx.TextureViewDimension2D, Multisampled: true},
	},
	{
		Name:        "shadow",
		Group:       1,
		Binding:     7,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeDepth, ViewDimension: gfx.TextureViewDimension2D},
		EntryPoints: []string{"fs"},
	},
	{Name: "filtering", Group: 1, Binding: 8, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}, EntryPoints: []string{"fs"}},
	{Name: "comparing", Group: 1, Binding: 9, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeComparison}, EntryPoints: []string{"fs"}},
	{
		Name:  "written",
		Group: 2,
		StorageTexture: gfx.StorageTextureBindingLayout{
			Access: gfx.StorageTextureAccessWriteOnly, Format: gfx.TextureFormatRGBA8Unorm, ViewDimension: gfx.TextureViewDimension2D,
		},
		EntryPoints: []string{"tally"},
	},
}

// sharedWGSL reads binding 0 from both its stages.
const sharedWGSL = `
@group(0) @binding(0) var<uniform> tint: vec4f;

@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
	return vec4f(corners[index] * tint.a, 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return tint;
}
`

// vertexInputsWGSL's one vertex entry point reads a structure of a vec2f at
// location 0, an f32 at location 1 and the vertex index, an i32 at location
// 2, and the instance index.
const vertexInputsWGSL = `
struct Corner {
	@location(0) position: vec2f,
	@location(1) shade: f32,
	@builtin(vertex_index) index: u32,
}

@vertex
fn corner(corner: Corner, @location(2) layer: i32, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
	return vec4f(corner.position * corner.shade, f32(layer) + f32(corner.index + instance), 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1);
}
`

// squaresWGSL writes the square of each invocation's index into binding 0.
const squaresWGSL = `
@group(0) @binding(0) var<storage, read_write> squares: array<u32>;

@compute @workgroup_size(4)
fn square(@builtin(global_invocation_id) id: vec3u) {
	squares[id.x] = id.x * id.x;
}
`

// createRenderPipeline creates a pipeline of wgsl's corner and paint, over a
// layout of groups, or the zero layout, reflected, when groups is nil,
// drawing triangles from buffers to a target of format, its descriptor
// adjusted by adjust unless nil.
func createRenderPipeline(t *testing.T, device gfx.Device, wgsl string, groups []gfx.BindGroupLayout, buffers []gfx.VertexBufferLayout, format gfx.TextureFormat, adjust func(descriptor *gfx.RenderPipelineDescriptor)) gfx.RenderPipeline {
	module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: wgsl})
	if err != nil {
		t.Errorf("CreateShaderModule answered %v", err)
	}
	defer device.ReleaseShaderModule(module)
	var layout gfx.PipelineLayout
	if groups != nil {
		if layout, err = device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: groups}); err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		}
		defer device.ReleasePipelineLayout(layout)
	}
	descriptor := gfx.RenderPipelineDescriptor{
		Layout: layout,
		Vertex: gfx.VertexState{Module: module, EntryPoint: "corner", Buffers: buffers},
		Fragment: gfx.FragmentState{Module: module, EntryPoint: "paint", Targets: []gfx.ColorTargetState{{
			Format: format, WriteMask: gfx.ColorWriteFlagAll,
		}}},
	}
	if adjust != nil {
		adjust(&descriptor)
	}
	pipeline, err := device.CreateRenderPipeline(descriptor)
	if err != nil {
		t.Errorf("CreateRenderPipeline answered %v", err)
	}
	return pipeline
}

// sampledSide is the side, in texels, of the texture drawSampledTexture
// samples and of the target it draws.
const sampledSide = 4

// sampledSize is the size of a texture sampledSide texels square.
var sampledSize = gfx.Extent3D{Width: sampledSide, Height: sampledSide, DepthOrArrayLayers: 1}

// sampledTexels are the texels createSampledTexture writes, each different.
var sampledTexels = func() []byte {
	texels := make([]byte, 4*sampledSide*sampledSide)
	for texel := range sampledSide * sampledSide {
		copy(texels[4*texel:], []byte{byte(16 * texel), byte(255 - 16*texel), byte(texel), 255})
	}
	return texels
}()

// createSampledTexture creates a texture sampledSide texels square holding
// sampledTexels, written at the next submit.
func createSampledTexture(t *testing.T, device gfx.Device) gfx.Texture {
	texture := createTexture(t, device, sampledSide)
	layout := gfx.ImageDataLayout{BytesPerRow: 4 * sampledSide, RowsPerImage: sampledSide}
	if err := device.WriteTexture(gfx.ImageCopyTexture{Texture: texture}, sampledTexels, layout, sampledSize); err != nil {
		t.Errorf("WriteTexture answered %v", err)
	}
	return texture
}

// drawSampledTexture writes sampledTexels into a texture, covers a target of
// the same size with it through coverTarget with draw, given an indirect
// buffer of a draw's arguments at 0 and an indexed draw's at 16, submits,
// copies the target into a buffer of 256-byte rows, and maps that for
// reading. The pipeline's layout is reflected when reflected is true,
// sampledLayout's otherwise.
func drawSampledTexture(t *testing.T, device gfx.Device, reflected bool, draw func(pass gfx.RenderPassEncoder, indirect gfx.Buffer)) gfx.Buffer {
	indices := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndex, []uint32{0, 1, 2})
	indirect := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndirect, []uint32{3, 1, 0, 0, 3, 1, 0, 0, 0})
	target := createTexture(t, device, sampledSide)
	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	coverTarget(t, device, encoder, reflected, createSampledTexture(t, device), target, func(pass gfx.RenderPassEncoder) {
		pass.SetIndexBuffer(indices, gfx.IndexFormatUint32, 0)
		draw(pass, indirect)
	})
	return readTexture(t, device, encoder, target)
}

// coverTarget records into encoder a render pass covering target, sampledSide
// texels square and cleared to transparent black, with picture through
// coveringWGSL, from a vertex buffer of corners, with draw. The pipeline's
// layout is reflected when reflected is true, sampledLayout's otherwise.
func coverTarget(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, reflected bool, picture, target gfx.Texture, draw func(pass gfx.RenderPassEncoder)) {
	pictureView, err := device.CreateTextureView(picture, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
	if err != nil {
		t.Errorf("CreateSampler answered %v", err)
	}
	var groups []gfx.BindGroupLayout
	if !reflected {
		groupLayout, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: sampledLayout.Entries[1:]})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		groups = []gfx.BindGroupLayout{groupLayout}
	}
	corner := gfx.VertexBufferLayout{ArrayStride: 8, Attributes: []gfx.VertexAttribute{{Format: gfx.VertexFormatFloat32x2}}}
	pipeline := createRenderPipeline(t, device, coveringWGSL, groups, []gfx.VertexBufferLayout{corner}, gfx.TextureFormatRGBA8Unorm, nil)
	if reflected {
		groups = []gfx.BindGroupLayout{device.RenderPipelineBindGroupLayout(pipeline, 0)}
	}
	group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: groups[0], Entries: []gfx.BindGroupEntry{
		{Binding: 1, TextureView: pictureView}, {Binding: 2, Sampler: sampler},
	}})
	if err != nil {
		t.Errorf("CreateBindGroup answered %v", err)
	}
	corners := createWrittenBuffer(t, device, gfx.BufferUsageFlagVertex, []float32{-1, -1, 3, -1, -1, 3})
	recordIntoTarget(t, device, encoder, target, gfx.RenderPassDepthStencilAttachment{}, func(pass gfx.RenderPassEncoder) {
		pass.SetPipeline(pipeline)
		pass.SetBindGroup(0, group, nil)
		pass.SetVertexBuffer(0, corners, 0)
		draw(pass)
	})
}

// clearedStencil is the stencil value paintTarget clears its depth-stencil
// attachment to.
const clearedStencil = 1

// paintTarget paints paintingWGSL over a target sampledSide texels square,
// cleared to transparent black, with set's pass state, through a pipeline of
// blend and depthStencil. A depth-stencil format draws with an attachment of
// it, its stencil cleared to clearedStencil. It submits, copies the target
// into a buffer of 256-byte rows, and maps that for reading.
func paintTarget(t *testing.T, device gfx.Device, blend gfx.BlendState, depthStencil gfx.DepthStencilState, set func(pass gfx.RenderPassEncoder)) gfx.Buffer {
	pipeline := createRenderPipeline(t, device, paintingWGSL, nil, nil, gfx.TextureFormatRGBA8Unorm, func(descriptor *gfx.RenderPipelineDescriptor) {
		descriptor.Fragment.Targets[0].Blend = blend
		descriptor.DepthStencil = depthStencil
	})
	var attachment gfx.RenderPassDepthStencilAttachment
	if depthStencil.Format != 0 {
		texture, err := device.CreateTexture(gfx.TextureDescriptor{Size: sampledSize, Format: depthStencil.Format, Usage: gfx.TextureUsageFlagRenderAttachment})
		if err != nil {
			t.Errorf("CreateTexture answered %v", err)
		}
		view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
		if err != nil {
			t.Errorf("CreateTextureView answered %v", err)
		}
		attachment = gfx.RenderPassDepthStencilAttachment{
			View: view, DepthLoadOp: gfx.LoadOpClear, DepthStoreOp: gfx.StoreOpDiscard, DepthClearValue: 1,
			StencilLoadOp: gfx.LoadOpClear, StencilStoreOp: gfx.StoreOpDiscard, StencilClearValue: clearedStencil,
		}
	}
	return drawIntoTarget(t, device, attachment, func(pass gfx.RenderPassEncoder) {
		pass.SetPipeline(pipeline)
		set(pass)
		pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
	})
}

// drawIntoTarget records draw into a render pass on a target sampledSide
// texels square, cleared to transparent black, and depthStencil, submits,
// copies the target into a buffer of 256-byte rows, and maps that for
// reading.
func drawIntoTarget(t *testing.T, device gfx.Device, depthStencil gfx.RenderPassDepthStencilAttachment, draw func(pass gfx.RenderPassEncoder)) gfx.Buffer {
	target := createTexture(t, device, sampledSide)
	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	recordIntoTarget(t, device, encoder, target, depthStencil, draw)
	return readTexture(t, device, encoder, target)
}

// recordIntoTarget records into encoder draw in a render pass on target,
// cleared to transparent black, and depthStencil.
func recordIntoTarget(t *testing.T, device gfx.Device, encoder gfx.CommandEncoder, target gfx.Texture, depthStencil gfx.RenderPassDepthStencilAttachment, draw func(pass gfx.RenderPassEncoder)) {
	targetView, err := device.CreateTextureView(target, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{
		ColorAttachments:       []gfx.RenderPassColorAttachment{{View: targetView, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore}},
		DepthStencilAttachment: depthStencil,
	})
	draw(pass)
	pass.End()
}

// readTexture copies texture, sampledSide texels square, after encoder's
// commands into a buffer of 256-byte rows, submits, and maps that for
// reading.
func readTexture(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, texture gfx.Texture) gfx.Buffer {
	readback, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 256 * sampledSide, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagCopyDst})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	encoder.CopyTextureToBuffer(texture, readback, []gfx.BufferTextureCopy{{
		BufferLayout: gfx.ImageDataLayout{BytesPerRow: 256, RowsPerImage: sampledSide},
		TextureBase:  gfx.ImageCopyTexture{Texture: texture},
		Size:         sampledSize,
	}})
	submitAndMap(t, device, encoder, readback, 256*sampledSide)
	return readback
}

// readBuffer copies size bytes of buffer after encoder's commands into a
// buffer, submits, and maps that for reading.
func readBuffer(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, buffer gfx.Buffer, size uint64) gfx.Buffer {
	readback, err := device.CreateBuffer(gfx.BufferDescriptor{Size: size, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagCopyDst})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	encoder.CopyBufferToBuffer(buffer, 0, readback, 0, size)
	submitAndMap(t, device, encoder, readback, size)
	return readback
}

// dispatchSquares dispatches squaresWGSL with dispatch, given an indirect
// buffer of 2, 1 and 1 workgroups, into a storage buffer of 8 squares,
// submits, copies it into a buffer, and maps that for reading. The
// pipeline's layout is reflected when reflected is true, explicit otherwise.
func dispatchSquares(t *testing.T, device gfx.Device, reflected bool, dispatch func(pass gfx.ComputePassEncoder, indirect gfx.Buffer)) gfx.Buffer {
	module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: squaresWGSL})
	if err != nil {
		t.Errorf("CreateShaderModule answered %v", err)
	}
	var layout gfx.PipelineLayout
	if !reflected {
		groupLayout, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{{
			Binding: 0, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage},
		}}})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		if layout, err = device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: []gfx.BindGroupLayout{groupLayout}}); err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		}
	}
	pipeline, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Layout: layout, Module: module, EntryPoint: "square"})
	if err != nil {
		t.Errorf("CreateComputePipeline answered %v", err)
	}
	squares, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 32, Usage: gfx.BufferUsageFlagStorage | gfx.BufferUsageFlagCopySrc})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: device.ComputePipelineBindGroupLayout(pipeline, 0), Entries: []gfx.BindGroupEntry{{Binding: 0, Buffer: squares}}})
	if err != nil {
		t.Errorf("CreateBindGroup answered %v", err)
	}
	indirect := createWrittenBuffer(t, device, gfx.BufferUsageFlagIndirect, []uint32{2, 1, 1})

	encoder, err := device.CreateCommandEncoder(gfx.CommandEncoderDescriptor{})
	if err != nil {
		t.Errorf("CreateCommandEncoder answered %v", err)
		return gfx.Buffer{}
	}
	pass := encoder.BeginComputePass(gfx.ComputePassDescriptor{})
	pass.SetPipeline(pipeline)
	pass.SetBindGroup(0, group, nil)
	dispatch(pass, indirect)
	pass.End()
	return readBuffer(t, device, encoder, squares, 32)
}

// checkTexture reads back readback, a texture sampledSide texels square
// copied into 256-byte rows, and checks that it holds texels row by row.
func checkTexture(h *harness, readback gfx.Buffer, texels []byte) {
	h.t.Helper()
	read := h.readBack(readback, 256*sampledSide)
	for row := range sampledSide {
		rowRead := read[256*row : 256*row+4*sampledSide]
		rowWanted := texels[4*sampledSide*row : 4*sampledSide*(row+1)]
		if !bytes.Equal(rowRead, rowWanted) {
			h.t.Errorf("row %d read % x, want % x", row, rowRead, rowWanted)
		}
	}
}

// checkSquares reads back readback, dispatchSquares', and checks that it
// holds the squares of 0 to 7.
func checkSquares(h *harness, readback gfx.Buffer) {
	h.t.Helper()
	read := h.readBack(readback, 32)
	want := make([]byte, 0, 32)
	for index := range uint32(8) {
		want = binary.LittleEndian.AppendUint32(want, index*index)
	}
	if !bytes.Equal(read, want) {
		h.t.Errorf("the dispatch wrote % x, want the squares of 0 to 7, % x", read, want)
	}
}

// createWrittenBuffer creates a buffer of usage, and CopyDst, holding
// values, a slice of fixed-size numbers, little-endian. The write lands at
// the next submit.
func createWrittenBuffer(t *testing.T, device gfx.Device, usage gfx.BufferUsageFlags, values any) gfx.Buffer {
	written, err := binary.Append(nil, binary.LittleEndian, values)
	if err != nil {
		t.Errorf("encoding %v answered %v", values, err)
	}
	buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: uint64(len(written)), Usage: usage | gfx.BufferUsageFlagCopyDst})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	if err := device.WriteBuffer(buffer, 0, written); err != nil {
		t.Errorf("WriteBuffer answered %v", err)
	}
	return buffer
}

// submitAndMap finishes encoder, submits it and maps size bytes of readback
// for reading.
func submitAndMap(t *testing.T, device gfx.Device, encoder gfx.StandaloneCommandEncoder, readback gfx.Buffer, size uint64) {
	buffer, err := encoder.Finish()
	if err != nil {
		t.Errorf("Finish answered %v", err)
		return
	}
	if err := device.Submit(buffer); err != nil {
		t.Errorf("Submit answered %v", err)
	}
	if err := device.MapBuffer(readback, gfx.MapModeRead, 0, size); err != nil {
		t.Errorf("MapBuffer answered %v", err)
	}
}

// sampledWGSL samples binding 1 with binding 2, tinted by binding 0, as
// sampledLayout lays them out.
const sampledWGSL = `
@group(0) @binding(0) var<uniform> tint: vec4f;
@group(0) @binding(1) var picture: texture_2d<f32>;
@group(0) @binding(2) var picker: sampler;

@fragment
fn shade(@location(0) coordinates: vec2f) -> @location(0) vec4f {
	return tint * textureSample(picture, picker, coordinates);
}
`

// sampledLayout lays out sampledWGSL's group: a uniform buffer, a float
// texture and a filtering sampler.
var sampledLayout = gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{
	{Binding: 0, Visibility: gfx.ShaderStageFlagFragment, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform}},
	{Binding: 1, Visibility: gfx.ShaderStageFlagFragment, Texture: gfx.TextureBindingLayout{
		SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension2D,
	}},
	{Binding: 2, Visibility: gfx.ShaderStageFlagFragment, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}},
}}

// createSampledResources creates the buffer, texture view and sampler
// sampledLayout lays out, and answers their bind group entries and the
// function releasing them.
func createSampledResources(t *testing.T, device gfx.Device) ([]gfx.BindGroupEntry, func()) {
	buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagUniform})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	texture := createTexture(t, device, 4)
	view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
	if err != nil {
		t.Errorf("CreateSampler answered %v", err)
	}
	entries := []gfx.BindGroupEntry{{Binding: 0, Buffer: buffer}, {Binding: 1, TextureView: view}, {Binding: 2, Sampler: sampler}}
	return entries, func() {
		device.ReleaseSampler(sampler)
		device.ReleaseTextureView(view)
		device.ReleaseTexture(texture)
		device.ReleaseBuffer(buffer)
	}
}

// clearFramebuffer records, in frame's encoder at order 0, a render pass
// clearing window's framebuffer to color, unless the frame has none.
func clearFramebuffer(t *testing.T, event gfx.DrawEvent, device gfx.Device, window platform.Window, color gfx.Color) {
	view := device.Framebuffer(event.Frame, window)
	if view == (gfx.TextureView{}) {
		return
	}
	encoder, err := device.Encoder(event.Frame, 0, "")
	if err != nil {
		t.Errorf("Encoder answered %v", err)
		return
	}
	encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
		View: view, LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: color,
	}}}).End()
}

// mapWrittenBuffer creates a MapRead buffer, writes written into it, lands the
// write with an empty submit, as gfx's writes land at the next submit, and
// maps it for reading.
func mapWrittenBuffer(t *testing.T, device gfx.Device, written []byte) gfx.Buffer {
	size := uint64(len(written))
	buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: size, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagCopyDst})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
		return buffer
	}
	if err := device.WriteBuffer(buffer, 0, written); err != nil {
		t.Errorf("WriteBuffer answered %v", err)
	}
	if err := device.Submit(); err != nil {
		t.Errorf("Submit answered %v", err)
	}
	if err := device.MapBuffer(buffer, gfx.MapModeRead, 0, size); err != nil {
		t.Errorf("MapBuffer answered %v", err)
	}
	return buffer
}

// createBindGroup creates a bind group of entries over a layout of
// layoutEntries.
func createBindGroup(t *testing.T, device gfx.Device, layoutEntries []gfx.BindGroupLayoutEntry, entries []gfx.BindGroupEntry) gfx.BindGroup {
	layout, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: layoutEntries})
	if err != nil {
		t.Errorf("CreateBindGroupLayout answered %v", err)
	}
	group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries})
	if err != nil {
		t.Errorf("CreateBindGroup answered %v", err)
	}
	return group
}

// createTexture creates an RGBA8Unorm texture side texels square, which can
// be written, sampled, drawn to and copied from.
func createTexture(t *testing.T, device gfx.Device, side uint32) gfx.Texture {
	texture, err := device.CreateTexture(gfx.TextureDescriptor{
		Size:   gfx.Extent3D{Width: side, Height: side, DepthOrArrayLayers: 1},
		Format: gfx.TextureFormatRGBA8Unorm,
		Usage: gfx.TextureUsageFlagCopyDst | gfx.TextureUsageFlagCopySrc | gfx.TextureUsageFlagTextureBinding |
			gfx.TextureUsageFlagRenderAttachment,
	})
	if err != nil {
		t.Errorf("CreateTexture answered %v", err)
	}
	return texture
}

// writeWholeTexture writes every texel of an RGBA8 texture side texels
// square, and answers WriteTexture's error.
func writeWholeTexture(device gfx.Device, texture gfx.Texture, side uint32) error {
	texels := bytes.Repeat([]byte{0xff, 0, 0xff, 0xff}, int(side*side))
	layout := gfx.ImageDataLayout{BytesPerRow: 4 * side, RowsPerImage: side}
	return device.WriteTexture(gfx.ImageCopyTexture{Texture: texture}, texels, layout, gfx.Extent3D{Width: side, Height: side, DepthOrArrayLayers: 1})
}
