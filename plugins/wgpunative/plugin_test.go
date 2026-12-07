//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"bytes"
	"errors"
	"fmt"
	"image"
	"image/color"
	"math"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"strings"
	"sync"
	"testing"
	"testing/fstest"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/host"
	"github.com/dvoyni/cog/plugins/input"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative"
	redist "github.com/dvoyni/cog/redist/wgpunative"
)

// init keeps the main goroutine on the main thread, where TestMain runs what
// the tests send to mainThread: the kernel is spawned there, and ticked, so
// host's and the surfaces' pinned tasks run there.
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

// writeEvent runs the harness's write under the Device's write lock.
type writeEvent struct{}

// pumpEvent runs the harness's edit under the WindowManager's write lock,
// then ProcessEvents.
type pumpEvent struct{}

// harness spawns a kernel of metronome, platform, gfx, wgpunative and itself,
// with input and host for the tests that open windows, from the
// main thread. It runs a function over the Device under its read or write
// lock, edits the WindowManager and pumps, draws frames, counting each
// DrawEvent, and quits the kernel, ticking the main thread, failing the test
// on every error logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	read       func(device gfx.Device)
	write      func(device gfx.ExclusiveDevice)
	edit       func(manager *platform.WindowManager)
	// readFrame runs over the Device after each frame's acquire, unless nil,
	// and frameEdit then over the WindowManager, before a ProcessEvents run
	// the frame's present waits for, unless nil.
	readFrame func(event gfx.DrawEvent, device gfx.Device)
	frameEdit func(manager *platform.WindowManager)
	quitted   bool
	// mutex guards logged, the errors the kernel logged, drawn, how many
	// DrawEvents gfx published, recovered, whether it published a
	// DeviceRecoveredEvent, mapped, the BufferMappedEvents it published not yet awaited, and
	// captured, the CapturedEvents it published not yet taken.
	mutex     sync.Mutex
	logged    []error
	drawn     int
	recovered bool
	mapped    []gfx.BufferMappedEvent
	captured  []capturedPicture
}

// capturedPicture is a CapturedEvent's status and what gfx.ReadCapture
// answered for it, read in a task its publication joins, before gfx releases
// its buffer.
type capturedPicture struct {
	status  gfx.CaptureStatus
	picture *image.NRGBA
	err     error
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

// spawn spawns the kernel with gfx's and wgpunative's configs, on the main
// thread, and answers Spawn's error.
func (h *harness) spawn(gfxConfig *gfx.Config, config *wgpunative.Config, plugins ...kernel.Plugin) error {
	return h.spawnConfigured(map[kernel.PluginName]any{gfx.PluginName: gfxConfig, wgpunative.PluginName: config}, plugins...)
}

// spawnConfigured spawns the kernel with configs, on the main thread, and
// answers Spawn's error.
func (h *harness) spawnConfigured(configs map[kernel.PluginName]any, plugins ...kernel.Plugin) error {
	var err error
	onMainThread(func() {
		var id kernel.KernelID
		id, err = h.supervisor.Spawn(configs, 2, slices.Concat([]kernel.Plugin{metronome.NewPlugin(), platform.NewPlugin()}, plugins, []kernel.Plugin{gfx.NewPlugin(), wgpunative.NewPlugin(), h})...)
		h.kernel = h.supervisor.GetKernel(id)
	})
	return err
}

// mustSpawn spawns as spawn does, and checks the spawn as mustHaveSpawned
// does.
func (h *harness) mustSpawn(gfxConfig *gfx.Config, config *wgpunative.Config) {
	h.t.Helper()
	h.mustHaveSpawned(h.spawn(gfxConfig, config))
}

// mustSpawnWithWindows spawns as mustSpawn does, with host opening
// the windows over the window system it picks, and skips the test on Linux
// with no display.
func (h *harness) mustSpawnWithWindows(gfxConfig *gfx.Config, config *wgpunative.Config) {
	h.t.Helper()
	if runtime.GOOS == "linux" && os.Getenv("DISPLAY") == "" && os.Getenv("WAYLAND_DISPLAY") == "" {
		h.t.Skip("no display")
	}
	h.mustHaveSpawned(h.spawn(gfxConfig, config, input.NewPlugin(), host.NewPlugin()))
}

// mustSpawnWithWindowsForced spawns as mustSpawnWithWindows does, over the
// Linux window system forced, and skips the test where variable, the one
// naming that system's display, is not set.
func (h *harness) mustSpawnWithWindowsForced(forced host.LinuxWindowSystem, variable string) {
	h.t.Helper()
	if runtime.GOOS != "linux" || os.Getenv(variable) == "" {
		h.t.Skipf("%s is not set on Linux", variable)
	}
	configs := map[kernel.PluginName]any{host.PluginName: &host.Config{LinuxWindowSystem: forced}}
	h.mustHaveSpawned(h.spawnConfigured(configs, input.NewPlugin(), host.NewPlugin()))
}

// mustHaveSpawned skips the test where err is wgpu-native finding no
// adapter, and fails it on another error.
func (h *harness) mustHaveSpawned(err error) {
	h.t.Helper()
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		h.t.Skip(err)
	}
	if err != nil {
		h.t.Fatal(err)
	}
}

// pump runs edit, unless nil, over the WindowManager under its write lock,
// then ProcessEvents.
func (h *harness) pump(edit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.edit = edit
	publishAndWait(h, pumpEvent{})
}

// openShownWindows opens count shown windows, and answers them.
func (h *harness) openShownWindows(count int) []platform.Window {
	h.t.Helper()
	return h.openWindows(testWindow, count)
}

// openWindows opens count windows of entry, and answers them.
func (h *harness) openWindows(entry platform.WindowEntry, count int) []platform.Window {
	h.t.Helper()
	windows := make([]platform.Window, count)
	h.pump(func(manager *platform.WindowManager) {
		for index := range windows {
			windows[index] = manager.Open(entry)
		}
	})
	return windows
}

// draw publishes a beat of the render track, ticking the main thread until
// its frame has presented, with readFrame run over the Device after the
// frame's acquire, and frameEdit over the WindowManager after it, each
// unless nil.
func (h *harness) draw(readFrame func(event gfx.DrawEvent, device gfx.Device), frameEdit func(manager *platform.WindowManager)) {
	h.t.Helper()
	h.readFrame, h.frameEdit = readFrame, frameEdit
	publishAndWait(h, gfx.RenderEvent{})
}

// drawUntilFramed pumps and draws beats, as an application's beats do,
// until one has a framebuffer for every one of windows, and runs readFrame
// over that beat alone, unless nil. It answers false when none has in 3s.
// A window shown gets its first framebuffer from a later beat, since its
// surface is created by a job the pump does not wait for.
func (h *harness) drawUntilFramed(windows []platform.Window, readFrame func(event gfx.DrawEvent, device gfx.Device)) bool {
	h.t.Helper()
	framed := false
	draw := func(event gfx.DrawEvent, device gfx.Device) {
		framed = !slices.ContainsFunc(windows, func(window platform.Window) bool {
			return device.Framebuffer(event.Frame, window) == gfx.TextureView{}
		})
		if framed && readFrame != nil {
			readFrame(event, device)
		}
	}
	for deadline := time.Now().Add(3 * time.Second); !framed && time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(draw, nil)
	}
	return framed
}

// mustDrawUntilFramed draws as drawUntilFramed does, and when no beat has a
// framebuffer for every one of windows in 3s fails the test, or on macOS
// skips it: a bare test binary's windows may open behind the terminal,
// wholly covered, and macOS answers every acquire of a covered window
// Occluded.
func (h *harness) mustDrawUntilFramed(windows []platform.Window, readFrame func(event gfx.DrawEvent, device gfx.Device)) {
	h.t.Helper()
	if h.drawUntilFramed(windows, readFrame) {
		return
	}
	if runtime.GOOS == "darwin" {
		h.t.Skipf("%v had no framebuffer in 3s: macOS answers a covered window Occluded, as a bare binary's behind the terminal", windows)
	}
	h.t.Fatalf("%v had no framebuffer in 3s", windows)
}

// readDevice runs read over the Device under its read lock.
func (h *harness) readDevice(read func(device gfx.Device)) {
	h.t.Helper()
	h.read = read
	publishAndWait(h, readEvent{})
}

// writeDevice runs write over the Device under its write lock.
func (h *harness) writeDevice(write func(device gfx.ExclusiveDevice)) {
	h.t.Helper()
	h.write = write
	publishAndWait(h, writeEvent{})
}

// publishAndWait publishes event, and ticks the main thread until the jobs
// it scheduled have run, failing the test when that takes over 5s.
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

// takeLogged answers the errors the kernel logged since the last call, which
// the test's end no longer fails on.
func (h *harness) takeLogged() []error {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	logged := h.logged
	h.logged = nil
	return logged
}

// awaitMap polls the Device until gfx publishes buffer's map resolved, and
// answers its status, failing the test when that takes over 5s.
func (h *harness) awaitMap(buffer gfx.Buffer) gfx.MapStatus {
	h.t.Helper()
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); time.Sleep(time.Millisecond) {
		h.readDevice(func(device gfx.Device) { device.Poll() })
		if status, published := h.takeMapped(buffer); published {
			return status
		}
	}
	h.t.Fatalf("gfx published no map of %v in 5s", buffer)
	return 0
}

// takeMapped answers the status of buffer's map, and whether gfx has
// published it since the last call.
func (h *harness) takeMapped(buffer gfx.Buffer) (gfx.MapStatus, bool) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	index := slices.IndexFunc(h.mapped, func(event gfx.BufferMappedEvent) bool { return event.Buffer == buffer })
	if index < 0 {
		return 0, false
	}
	status := h.mapped[index].Status
	h.mapped = slices.Delete(h.mapped, index, index+1)
	return status, true
}

// readBack waits for buffer's map to be published mapped, failing the test
// when it is not, and answers a copy of its first size bytes, unmapping it.
func (h *harness) readBack(buffer gfx.Buffer, size uint64) []byte {
	h.t.Helper()
	if status := h.awaitMap(buffer); status != gfx.MapStatusMapped {
		h.t.Fatalf("%v's map was published %v, want mapped", buffer, status)
	}
	var read []byte
	h.readDevice(func(device gfx.Device) {
		mapped, err := device.MappedRange(buffer, 0, size)
		if err != nil {
			h.t.Errorf("MappedRange answered %v", err)
			return
		}
		read = bytes.Clone(mapped)
		if err := device.UnmapBuffer(buffer); err != nil {
			h.t.Errorf("UnmapBuffer answered %v", err)
		}
	})
	return read
}

// capture requests window's capture and draws beats, running draw over each
// beat that has window's framebuffer, until its picture is read, failing the
// test when none is in 5s, or the capture holds none. A capture whose beat
// did not acquire the window is requested again.
func (h *harness) capture(window platform.Window, draw func(event gfx.DrawEvent, device gfx.Device)) *image.NRGBA {
	h.t.Helper()
	request := func(device gfx.Device) {
		if err := device.RequestCapture(window); err != nil {
			h.t.Errorf("RequestCapture answered %v", err)
		}
	}
	h.readDevice(request)
	for deadline := time.Now().Add(5 * time.Second); time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			if device.Framebuffer(event.Frame, window) != (gfx.TextureView{}) {
				draw(event, device)
			}
		}, nil)
		h.mutex.Lock()
		captured := h.captured
		h.captured = nil
		h.mutex.Unlock()
		for _, picture := range captured {
			if picture.status == gfx.CaptureStatusNotAcquired {
				h.readDevice(request)
				continue
			}
			if picture.err != nil {
				h.t.Fatalf("reading %v's capture answered %v", window, picture.err)
			}
			return picture.picture
		}
	}
	h.t.Fatalf("no beat in 5s published %v's capture", window)
	return nil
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
	return []kernel.PluginName{gfx.PluginName, platform.PluginName}
}

func (h *harness) Init(c *kernel.Configurator, _ any) error {
	read := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, device kernel.Read[gfx.Device]) kernel.NoResult {
		h.read(device.Get())
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event readEvent) (readEvent, kernel.JobHandle) {
		return event, ex.Schedule(read, kernel.NoArg{}, in).Handle()
	})
	write := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, device kernel.Write[gfx.Device]) kernel.NoResult {
		h.write(gfx.ElevateDeviceAccess(device))
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event writeEvent) (writeEvent, kernel.JobHandle) {
		return event, ex.Schedule(write, kernel.NoArg{}, in).Handle()
	})
	platformTasks, _ := c.Resource[platform.Tasks]()
	edit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		if h.edit != nil {
			h.edit(manager.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event pumpEvent) (pumpEvent, kernel.JobHandle) {
		edited := ex.Schedule(edit, kernel.NoArg{}, in)
		return event, ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited.Handle()).Handle()
	})
	readFrame := c.RegisterTask1(func(k *kernel.Kernel, event gfx.DrawEvent, device kernel.Read[gfx.Device]) kernel.NoResult {
		if h.readFrame != nil {
			h.readFrame(event, device.Get())
		}
		return kernel.NoResult{}
	})
	frameEdit := c.RegisterTask1(func(k *kernel.Kernel, _ kernel.NoArg, manager kernel.Write[*platform.WindowManager]) kernel.NoResult {
		if h.frameEdit != nil {
			h.frameEdit(manager.Get())
		}
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.drawn++
		h.mutex.Unlock()
		read := ex.Schedule(readFrame, event, event.Ready).Handle()
		if h.frameEdit == nil {
			return event, ex.Join(in, read)
		}
		edited := ex.Schedule(frameEdit, kernel.NoArg{}, read).Handle()
		return event, ex.Join(in, ex.Schedule(platformTasks.ProcessEvents, kernel.NoArg{}, edited).Handle())
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DeviceRecoveredEvent) (gfx.DeviceRecoveredEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.recovered = true
		h.mutex.Unlock()
		return event, in
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.BufferMappedEvent) (gfx.BufferMappedEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.mapped = append(h.mapped, event)
		h.mutex.Unlock()
		return event, in
	})
	readCapture := c.RegisterTask1(func(k *kernel.Kernel, event gfx.CapturedEvent, device kernel.Read[gfx.Device]) kernel.NoResult {
		picture, err := gfx.ReadCapture(device.Get(), event)
		h.mutex.Lock()
		h.captured = append(h.captured, capturedPicture{status: event.Status, picture: picture, err: err})
		h.mutex.Unlock()
		return kernel.NoResult{}
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.CapturedEvent) (gfx.CapturedEvent, kernel.JobHandle) {
		return event, ex.Schedule(readCapture, event, in).Handle()
	})
	return nil
}

func (*harness) Start(*kernel.Kernel) error { return nil }

func (*harness) Stop(*kernel.Kernel) error { return nil }

func (*harness) Destroy() error { return nil }

func (h *harness) LogErr(_ kernel.KernelID, err error) {
	h.mutex.Lock()
	defer h.mutex.Unlock()
	h.logged = append(h.logged, err)
}

func (*harness) LogWarn(kernel.KernelID, string, ...any) {}

func (*harness) LogDebug(kernel.KernelID, string, ...any) {}

// hardwareBackends are the backends wgpu-native offers on this system.
var hardwareBackends = map[string][]gfx.Backend{
	"darwin":  {gfx.BackendMetal},
	"linux":   {gfx.BackendVulkan},
	"windows": {gfx.BackendVulkan, gfx.BackendDX12},
}[runtime.GOOS]

// TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter skips where there
// is none, as where the only adapter is a CPU one, lavapipe under WSL.
func TestAKernelWithGfxAndWgpunativeStartsOnAHardwareAdapter(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, &wgpunative.Config{HardwareAdapterOnly: true})

	h.readDevice(func(device gfx.Device) {
		info := device.AdapterInfo()
		if info.Name == "" || info.DeviceType == gfx.DeviceTypeCPU || !slices.Contains(hardwareBackends, info.Backend) {
			t.Errorf("AdapterInfo answered %+v, want a named hardware adapter on one of %v", info, hardwareBackends)
		}
		if features := device.Features(); features != 0 {
			t.Errorf("Features answered %#x, want none", features)
		}
		if limits := device.Limits(); limits != gfx.DefaultLimits() {
			t.Errorf("Limits answered %+v, want the defaults", limits)
		}
	})
}

func TestConfigBackendPicksTheBackend(t *testing.T) {
	for _, backend := range hardwareBackends {
		t.Run(fmt.Sprint(backend), func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, &wgpunative.Config{Backend: backend})

			h.readDevice(func(device gfx.Device) {
				if info := device.AdapterInfo(); info.Backend != backend {
					t.Errorf("AdapterInfo answered %+v, want %v", info, backend)
				}
			})
		})
	}
}

func TestGLAndSoftwareAreNeverChosen(t *testing.T) {
	for _, backend := range []gfx.Backend{gfx.BackendGL, gfx.BackendBrowserWebGPU, gfx.BackendSoftware} {
		h := newHarness(t)
		if err := h.spawn(nil, &wgpunative.Config{Backend: backend}); err == nil {
			t.Errorf("Spawn answered no error for backend %v", backend)
		}
	}
}

// TestForceFallbackAdapterStartsOnTheSoftwareAdapter runs where wgpu-native
// has a software adapter, WARP on DX12 and lavapipe on Vulkan, and skips
// where it has none, as on Metal.
func TestForceFallbackAdapterStartsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	err := h.spawn(&gfx.Config{ForceFallbackAdapter: true}, nil)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Skipf("wgpu-native has no software adapter here: %v", err)
	}
	if err != nil {
		t.Fatal(err)
	}

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the software adapter", info)
		}
	})
}

// TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter asks again for
// the software adapter, and skips where wgpu-native has none, as on Metal,
// once the spawn's error says it asked.
func TestAMachineWithNoHardwareAdapterStartsOnTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.HideHardwareAdapters(t)
	err := h.spawn(nil, nil)
	if fallbackRequests() != 1 {
		t.Errorf("the software adapter was asked for %d times, want once", fallbackRequests())
	}
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		if !strings.Contains(err.Error(), "nor the software adapter") {
			t.Errorf("Spawn answered %v, want an error saying neither adapter was found", err)
		}
		t.Skipf("wgpu-native has no software adapter here: %v", err)
	}
	if err != nil {
		t.Fatal(err)
	}

	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the software adapter", info)
		}
	})
}

func TestConfigHardwareAdapterOnlyFailsSpawnOnAMachineWithNoHardwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.HideHardwareAdapters(t)

	if err := h.spawn(nil, &wgpunative.Config{HardwareAdapterOnly: true}); !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Errorf("Spawn answered %v, want %v", err, wgpunative.ErrNoAdapter)
	}
	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
}

func TestConfigHardwareAdapterOnlyFailsSpawnWhereTheOnlyAdapterIsACPUOne(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.AnswerCPUAdapters(t)

	if err := h.spawn(nil, &wgpunative.Config{HardwareAdapterOnly: true}); !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Errorf("Spawn answered %v, want %v", err, wgpunative.ErrNoAdapter)
	}
	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
}

// TestACPUAdapterAnsweredFirstIsTheSoftwareAdapter skips where wgpu-native
// finds no adapter.
func TestACPUAdapterAnsweredFirstIsTheSoftwareAdapter(t *testing.T) {
	h := newHarness(t)
	fallbackRequests := wgpunative.AnswerCPUAdapters(t)
	h.mustSpawn(nil, nil)

	if fallbackRequests() != 0 {
		t.Errorf("the software adapter was asked for %d times, want never", fallbackRequests())
	}
	h.readDevice(func(device gfx.Device) {
		if info := device.AdapterInfo(); info.DeviceType != gfx.DeviceTypeCPU {
			t.Errorf("AdapterInfo answered %+v, want the CPU adapter", info)
		}
	})
}

func TestALimitBeyondTheAdaptersFailsSpawnNamingIt(t *testing.T) {
	h := newHarness(t)
	limits := gfx.DefaultLimits()
	limits.MaxTextureDimension2D = 1 << 30

	err := h.spawn(&gfx.Config{RequiredLimits: limits}, nil)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Skip(err)
	}
	if err == nil || !strings.Contains(err.Error(), "MaxTextureDimension2D") {
		t.Errorf("Spawn answered %v, want an error naming MaxTextureDimension2D", err)
	}
}

func TestShadersArePreprocessedByLibsShader(t *testing.T) {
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

func TestAnEmptyFrameIsDrawnAndAnEmptySubmitAndWaitIdleSucceed(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	publishAndWait(h, gfx.RenderEvent{})
	h.mutex.Lock()
	drawn := h.drawn
	h.mutex.Unlock()
	if drawn != 1 {
		t.Errorf("gfx published %d DrawEvents for a RenderEvent, want 1", drawn)
	}
	h.writeDevice(func(device gfx.ExclusiveDevice) {
		if err := device.Submit(); err != nil {
			t.Errorf("Submit answered %v", err)
		}
		if err := device.WaitIdle(); err != nil {
			t.Errorf("WaitIdle answered %v", err)
		}
	})
}

func TestTheKernelQuitsCleanlyAndSpawnsAgain(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	if !h.quit() {
		t.Fatal("the kernel did not quit in 5s")
	}
	again := newHarness(t)
	again.mustSpawn(nil, nil)
}

func TestAKernelWithWgpunativeLoadsTheLibraryTheBuildEmbeds(t *testing.T) {
	h := newHarness(t)
	if err := h.spawn(nil, nil); err != nil && !errors.Is(err, wgpunative.ErrNoAdapter) {
		t.Fatalf("Spawn answered %v, want nil, or no adapter once the library loaded", err)
	}
}

func TestALibraryDirHoldingNoWgpuNativeFailsTheSpawnNamingTheFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), redist.File)
	if err := os.WriteFile(path, []byte("no library"), 0o644); err != nil {
		t.Fatal(err)
	}
	h := newHarness(t)
	err := h.spawn(nil, &wgpunative.Config{LibraryDir: filepath.Dir(path)})
	if err == nil || !strings.Contains(err.Error(), path) {
		t.Errorf("Spawn answered %v, want an error naming %s", err, path)
	}
}

func TestListingTheRecordingPluginBesideWgpunativePanicsAtSpawnNamingBoth(t *testing.T) {
	for _, test := range []struct {
		name    string
		plugins []kernel.Plugin
		want    string
	}{
		{"recording after wgpunative", []kernel.Plugin{wgpunative.NewPlugin(), recording.NewPlugin()},
			`plugin "gfx/recording" binding gfx.BackendSocket panicked: the socket is already bound, by "wgpunative"`},
		{"wgpunative after recording", []kernel.Plugin{recording.NewPlugin(), wgpunative.NewPlugin()},
			`plugin "wgpunative" binding gfx.BackendSocket panicked: the socket is already bound, by "gfx/recording"`},
	} {
		t.Run(test.name, func(t *testing.T) {
			supervisor := kernel.NewSupervisor(nil)
			t.Cleanup(supervisor.Quit)
			defer func() {
				if recovered := recover(); recovered == nil || !strings.Contains(fmt.Sprint(recovered), test.want) {
					t.Fatalf("Spawn panicked with %v, want a panic saying %q", recovered, test.want)
				}
			}()
			supervisor.Spawn(nil, 1, slices.Concat([]kernel.Plugin{platform.NewPlugin(), metronome.NewPlugin(), gfx.NewPlugin()}, test.plugins)...)
		})
	}
}

// testWindow is the window the surface tests open: shown, since a hidden
// window acquires no framebuffer.
var testWindow = platform.WindowEntry{Title: fmt.Sprintf("wgpunative test %d", os.Getpid()), Size: platform.Size{Width: 320, Height: 240}}

// clearFramebuffer clears window's framebuffer in event's frame to color
// with a render pass of the frame's encoder.
func clearFramebuffer(t *testing.T, event gfx.DrawEvent, device gfx.Device, window platform.Window, color gfx.Color) {
	encoder, err := device.Encoder(event.Frame, 0, "")
	if err != nil {
		t.Errorf("Encoder answered %v", err)
		return
	}
	encoder.BeginRenderPass(gfx.RenderPassDescriptor{ColorAttachments: []gfx.RenderPassColorAttachment{{
		View: device.Framebuffer(event.Frame, window), LoadOp: gfx.LoadOpClear, StoreOp: gfx.StoreOpStore, ClearValue: color,
	}}}).End()
}

// TestEachCaptureHoldsTheColourItsFrameClearedTo captures through gfx's
// RequestCapture, on the default adapter and on the software one, which
// skips where there is none, as on macOS.
func TestEachCaptureHoldsTheColourItsFrameClearedTo(t *testing.T) {
	for _, adapter := range []struct {
		name   string
		config *gfx.Config
	}{{"default", nil}, {"software", &gfx.Config{ForceFallbackAdapter: true}}} {
		t.Run(adapter.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawnWithWindows(adapter.config, nil)
			windows := h.openShownWindows(1)
			h.mustDrawUntilFramed(windows, nil)
			var framebuffer platform.Size
			h.pump(func(manager *platform.WindowManager) { framebuffer = manager.FramebufferSize(windows[0]) })

			for _, want := range []color.NRGBA{{R: 0xFF, A: 0xFF}, {B: 0xFF, A: 0xFF}} {
				picture := h.capture(windows[0], func(event gfx.DrawEvent, device gfx.Device) {
					clearFramebuffer(t, event, device, windows[0], gfx.Color{R: float64(want.R) / 0xFF, B: float64(want.B) / 0xFF, A: 1})
				})
				if size := picture.Bounds().Size(); size != image.Pt(framebuffer.Width, framebuffer.Height) {
					t.Errorf("the capture is %v, want the window's framebuffer, %v", size, framebuffer)
				}
				checkPicture(t, picture, func(int, int) color.NRGBA { return want })
			}
		})
	}
}

// TestAHostWindowOnLinuxIsDrawnInto captures a window
// host opens over X11 and over Wayland, each forced, cleared red,
// as the capture test does over the window system host picks, so
// that both are drawn into wherever both run.
func TestAHostWindowOnLinuxIsDrawnInto(t *testing.T) {
	for _, test := range []struct {
		name     string
		forced   host.LinuxWindowSystem
		variable string
		system   platform.WindowSystem
	}{
		{"X11", host.LinuxWindowSystemX11, "DISPLAY", platform.WindowSystemX11},
		{"Wayland", host.LinuxWindowSystemWayland, "WAYLAND_DISPLAY", platform.WindowSystemWayland},
	} {
		t.Run(test.name, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawnWithWindowsForced(test.forced, test.variable)
			window := h.openShownWindows(1)[0]
			h.mustDrawUntilFramed([]platform.Window{window}, nil)
			var native platform.NativeHandle
			h.pump(func(manager *platform.WindowManager) { native = manager.Native(window) })
			if native.System != test.system {
				t.Fatalf("the window's native handle is %+v, want a %s one", native, test.name)
			}

			want := color.NRGBA{R: 0xFF, A: 0xFF}
			picture := h.capture(window, func(event gfx.DrawEvent, device gfx.Device) {
				clearFramebuffer(t, event, device, window, gfx.Color{R: 1, A: 1})
			})

			if size := picture.Bounds().Size(); size != image.Pt(testWindow.Size.Width, testWindow.Size.Height) {
				t.Errorf("the capture is %v, want the window's framebuffer at scale 1, %v", size, testWindow.Size)
			}
			checkPicture(t, picture, func(int, int) color.NRGBA { return want })
		})
	}
}

// checkPicture checks that each pixel of picture is what want answers for
// it, failing the test at the first that is not.
func checkPicture(t *testing.T, picture *image.NRGBA, want func(x, y int) color.NRGBA) {
	t.Helper()
	for y := range picture.Bounds().Dy() {
		for x := range picture.Bounds().Dx() {
			if got, wanted := picture.NRGBAAt(x, y), want(x, y); got != wanted {
				t.Fatalf("the capture's pixel at %d,%d is %v, want %v", x, y, got, wanted)
			}
		}
	}
}

// TestClosingAWindowBetweenItsAcquireAndPresentStallsNeitherTheOtherNorTheQuit
// closes one of two windows after both acquired: gfx presents only the one
// still open, and releases the closed one's surface with its framebuffer
// unpresented, which hangs Wayland and stalls DX12 if presented.
func TestClosingAWindowBetweenItsAcquireAndPresentStallsNeitherTheOtherNorTheQuit(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	windows := h.openShownWindows(2)
	closed, kept := windows[0], windows[1]
	h.mustDrawUntilFramed(windows, nil)

	acquiredBoth := false
	for deadline := time.Now().Add(3 * time.Second); !acquiredBoth && time.Now().Before(deadline); {
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			acquiredBoth = device.Framebuffer(event.Frame, closed) != gfx.TextureView{} && device.Framebuffer(event.Frame, kept) != gfx.TextureView{}
		}, func(manager *platform.WindowManager) {
			if acquiredBoth {
				manager.Close(closed)
			}
		})
	}
	if !acquiredBoth {
		t.Fatal("no beat in 3s acquired both windows")
	}
	h.pump(func(manager *platform.WindowManager) {
		if manager.IsOpen(closed) {
			t.Errorf("%v is open after its close", closed)
		}
	})
	for range 10 {
		started := time.Now()
		h.mustDrawUntilFramed([]platform.Window{kept}, func(event gfx.DrawEvent, device gfx.Device) {
			clearFramebuffer(t, event, device, kept, gfx.Color{G: 1, A: 1})
		})
		if took := time.Since(started); took > 500*time.Millisecond {
			t.Errorf("a frame of %v took %v after %v closed mid-frame, want under 500ms", kept, took, closed)
		}
	}
}

// TestACoveredMacOSWindowIsSkippedWithoutLogging covers a window with a
// larger one opened over it, both centred: macOS answers its acquires
// Occluded, which skips it, as a Timeout, while the other draws, and the
// harness fails the test on anything logged.
func TestACoveredMacOSWindowIsSkippedWithoutLogging(t *testing.T) {
	if runtime.GOOS != "darwin" {
		t.Skip("only macOS answers a covered window Occluded")
	}
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	covered := h.openShownWindows(1)[0]
	h.mustDrawUntilFramed([]platform.Window{covered}, nil)
	var cover platform.Window
	h.pump(func(manager *platform.WindowManager) {
		entry := testWindow
		entry.Size = platform.Size{Width: 3 * testWindow.Size.Width, Height: 3 * testWindow.Size.Height}
		cover = manager.Open(entry)
	})

	skipped := 0
	for deadline := time.Now().Add(3 * time.Second); skipped < 10 && time.Now().Before(deadline); {
		h.pump(nil)
		h.draw(func(event gfx.DrawEvent, device gfx.Device) {
			if device.Framebuffer(event.Frame, covered) == (gfx.TextureView{}) && device.Framebuffer(event.Frame, cover) != (gfx.TextureView{}) {
				skipped++
				clearFramebuffer(t, event, device, cover, gfx.Color{B: 1, A: 1})
			} else {
				skipped = 0
			}
		}, nil)
	}
	if skipped < 10 {
		t.Skipf("macOS did not answer %v covered by %v Occluded for 10 beats in 3s", covered, cover)
	}
}

// TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile is
// platformtest's round trip of the same name over a window cleared and
// presented every beat, on Wayland alone: there a window leaves fullscreen
// only at the next frame drawn in it, so the suite's test, whose window draws
// none, skips there and covers every other system. The test skips where the compositor applies no
// fullscreen.
func TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindows(nil, nil)
	window := h.openShownWindows(1)[0]
	var system platform.WindowSystem
	h.pump(func(manager *platform.WindowManager) { system = manager.Native(window).System })
	if system != platform.WindowSystemWayland {
		t.Skip("platformtest's test of the same name covers leaving fullscreen off Wayland")
	}
	goFullscreenAndBack(t, h, window)
}

// TestAHostWindowOnWaylandGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile
// is the round trip of TestAWindowGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile
// over a window host opens over Wayland, forced: the window takes
// the fullscreen configure's size, and the size asked meanwhile as it
// leaves.
func TestAHostWindowOnWaylandGoesFullscreenAndComesBackAtTheSizeAskedMeanwhile(t *testing.T) {
	h := newHarness(t)
	h.mustSpawnWithWindowsForced(host.LinuxWindowSystemWayland, "WAYLAND_DISPLAY")
	goFullscreenAndBack(t, h, h.openShownWindows(1)[0])
}

// goFullscreenAndBack sets window, a shown window of testWindow's size,
// fullscreen while it is cleared and presented every beat, asks a size of
// it while it is, and takes it out of fullscreen: it fails the test unless
// the window grows fullscreen, keeps its size at the size asked, and comes
// back at the size asked, and skips it where the compositor applies no
// fullscreen.
func goFullscreenAndBack(t *testing.T, h *harness, window platform.Window) {
	t.Helper()
	h.mustDrawUntilFramed([]platform.Window{window}, nil)
	var size platform.Size
	// drawUntil pumps and draws a beat until done answers true of the
	// window's size read before the beat, and answers false when that takes
	// over 5s.
	drawUntil := func(done func(size platform.Size) bool) bool {
		finished := false
		for deadline := time.Now().Add(5 * time.Second); !finished && time.Now().Before(deadline); {
			h.pump(func(manager *platform.WindowManager) {
				size = manager.Size(window)
				finished = done(size)
			})
			h.draw(func(event gfx.DrawEvent, device gfx.Device) {
				if device.Framebuffer(event.Frame, window) != (gfx.TextureView{}) {
					clearFramebuffer(t, event, device, window, gfx.Color{G: 1, A: 1})
				}
			}, nil)
		}
		return finished
	}

	h.pump(func(manager *platform.WindowManager) { manager.SetFullscreen(window, true) })
	if !drawUntil(func(size platform.Size) bool {
		return size.Width > testWindow.Size.Width && size.Height > testWindow.Size.Height
	}) {
		t.Skipf("the window stayed at %v in 5s after it was set fullscreen: the compositor applies none", size)
	}

	fullscreen, asked := size, platform.Size{Width: 400, Height: 300}
	h.pump(func(manager *platform.WindowManager) { manager.SetSize(window, asked) })
	h.pump(func(manager *platform.WindowManager) {
		if got := manager.Size(window); got != fullscreen {
			t.Errorf("the fullscreen window went from %v to %v at a size asked, want it kept", fullscreen, got)
		}
		manager.SetFullscreen(window, false)
	})

	if !drawUntil(func(size platform.Size) bool { return size == asked }) {
		t.Errorf("the window is %v 5s after it left fullscreen, want the size asked while fullscreen, %v", size, asked)
	}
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

// TestBytesWrittenIntoABufferMappedAtCreationAreReadBackThroughAMap lands
// the bytes with an empty submit: a buffer that cannot be mapped for writing
// is mapped at its creation through a staging copy, which lands at the next
// submit, as gfx's writes do.
func TestBytesWrittenIntoABufferMappedAtCreationAreReadBackThroughAMap(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	written := []byte("mapped at create")
	size := uint64(len(written))
	var buffer gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		var err error
		buffer, err = device.CreateBuffer(gfx.BufferDescriptor{Size: size, Usage: gfx.BufferUsageFlagMapRead, MappedAtCreation: true})
		if err != nil {
			t.Fatalf("CreateBuffer answered %v", err)
		}
		mapped, err := device.MappedRange(buffer, 0, size)
		if err != nil {
			t.Fatalf("MappedRange of the buffer mapped at its creation answered %v", err)
		}
		copy(mapped, written)
		if err := device.UnmapBuffer(buffer); err != nil {
			t.Errorf("UnmapBuffer answered %v", err)
		}
		if err := device.Submit(); err != nil {
			t.Errorf("Submit answered %v", err)
		}
		if err := device.MapBuffer(buffer, gfx.MapModeRead, 0, size); err != nil {
			t.Errorf("MapBuffer answered %v", err)
		}
	})
	if read := h.readBack(buffer, size); !bytes.Equal(read, written) {
		t.Errorf("the map read %q, want %q", read, written)
	}
}

// TestABufferMappedAtItsFailedCreationAnswersNoRange creates a buffer for
// both mapped reads and storage, which wgpu-native refuses, leaving it
// invalid and unmapped: its range answers an error, as wgpu-native answers
// no bytes for it.
func TestABufferMappedAtItsFailedCreationAnswersNoRange(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagStorage, MappedAtCreation: true})
		if err != nil {
			t.Fatalf("CreateBuffer answered %v, want its error logged", err)
		}
		if _, err := device.MappedRange(buffer, 0, 16); err == nil {
			t.Error("MappedRange answered no error for a buffer whose creation failed")
		}
	})
	if logged := h.takeLogged(); len(logged) == 0 {
		t.Error("nothing was logged for the failed creation")
	}
}

func TestAMapOfABufferWithoutMapReadIsPublishedFailedWithItsErrorLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	var buffer gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		var err error
		if buffer, err = device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagCopyDst}); err != nil {
			t.Fatalf("CreateBuffer answered %v", err)
		}
		if err := device.MapBuffer(buffer, gfx.MapModeRead, 0, 16); err != nil {
			t.Errorf("MapBuffer answered %v, want its failure published", err)
		}
	})
	if status := h.awaitMap(buffer); status != gfx.MapStatusFailed {
		t.Errorf("the map was published %v, want failed", status)
	}
	if logged := h.takeLogged(); len(logged) == 0 {
		t.Error("nothing was logged for the failed map")
	}
}

func TestAMapForNeitherReadingNorWritingAnswersAnError(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagMapRead})
		if err != nil {
			t.Fatalf("CreateBuffer answered %v", err)
		}
		for _, mode := range []gfx.MapMode{0, gfx.MapModeRead | gfx.MapModeWrite} {
			if err := device.MapBuffer(buffer, mode, 0, 16); err == nil {
				t.Errorf("MapBuffer answered no error for the mode %#x", mode)
			}
		}
	})
}

// TestARangeOutsideTheMapOrUnalignedAnswersAnError asks for ranges
// wgpu-native refuses, which the fork's release answers no bytes for where
// upstream's aborted the process, and for one of its whole-map size.
func TestARangeOutsideTheMapOrUnalignedAnswersAnError(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	var buffer gfx.Buffer
	h.readDevice(func(device gfx.Device) {
		var err error
		if buffer, err = device.CreateBuffer(gfx.BufferDescriptor{Size: 32, Usage: gfx.BufferUsageFlagMapRead}); err != nil {
			t.Fatalf("CreateBuffer answered %v", err)
		}
		if _, err := device.MappedRange(buffer, 0, 16); err == nil {
			t.Error("MappedRange answered no error for a buffer never mapped")
		}
		if err := device.MapBuffer(buffer, gfx.MapModeRead, 8, 16); err != nil {
			t.Errorf("MapBuffer answered %v", err)
		}
	})
	if status := h.awaitMap(buffer); status != gfx.MapStatusMapped {
		t.Fatalf("the map was published %v, want mapped", status)
	}
	h.readDevice(func(device gfx.Device) {
		for _, outside := range []struct{ offset, size uint64 }{{0, 8}, {8, 24}, {16, 16}, {12, 4}, {8, 6}, {8, math.MaxUint64}} {
			if _, err := device.MappedRange(buffer, outside.offset, outside.size); err == nil {
				t.Errorf("MappedRange answered no error for %d bytes at %d, of a map of 16 bytes at 8", outside.size, outside.offset)
			}
		}
		for _, inside := range []struct{ offset, size uint64 }{{8, 16}, {16, 8}, {24, 0}} {
			if mapped, err := device.MappedRange(buffer, inside.offset, inside.size); err != nil || uint64(len(mapped)) != inside.size {
				t.Errorf("MappedRange answered %d bytes, %v, for %d bytes at %d", len(mapped), err, inside.size, inside.offset)
			}
		}
		if err := device.UnmapBuffer(buffer); err != nil {
			t.Errorf("UnmapBuffer answered %v", err)
		}
		if _, err := device.MappedRange(buffer, 8, 16); err == nil {
			t.Error("MappedRange answered no error after the unmap")
		}
	})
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

// TestATextureWrittenWholeAndItsViewsAreCreatedAndReleased fails on any
// validation error logged, as of a descriptor converted wrongly.
func TestATextureWrittenWholeAndItsViewsAreCreatedAndReleased(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		texture := createTexture(t, device, 4)
		if err := writeWholeTexture(device, texture, 4); err != nil {
			t.Errorf("WriteTexture answered %v", err)
		}
		for _, descriptor := range []gfx.TextureViewDescriptor{{}, {
			Label: "explicit", Format: gfx.TextureFormatRGBA8Unorm, Dimension: gfx.TextureViewDimension2D,
			Aspect: gfx.TextureAspectAll, MipLevelCount: 1, ArrayLayerCount: 1,
		}} {
			view, err := device.CreateTextureView(texture, descriptor)
			if err != nil {
				t.Errorf("CreateTextureView answered %v for %+v", err, descriptor)
				continue
			}
			device.ReleaseTextureView(view)
		}
		device.ReleaseTexture(texture)
	})
}

// TestATextureWrittenAndClearedThroughItsViewSubmits fails on any
// validation error logged, as of a pass wgpu-native refuses.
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

// TestATextureOfNoFormatAnswersAnError asks for a texture wgpu-native would
// abort the process on.
func TestATextureOfNoFormatAnswersAnError(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		if _, err := device.CreateTexture(gfx.TextureDescriptor{
			Size: gfx.Extent3D{Width: 4, Height: 4, DepthOrArrayLayers: 1}, Usage: gfx.TextureUsageFlagTextureBinding,
		}); err == nil {
			t.Error("CreateTexture answered no error for a texture of no format")
		}
	})
}

func TestASamplerIsCreatedAsDescribedAndAnInvalidOneLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	linear := gfx.SamplerDescriptor{
		MagFilter: gfx.FilterModeLinear, MinFilter: gfx.FilterModeLinear, MipmapFilter: gfx.FilterModeLinear,
		Anisotropy: 16,
	}
	h.readDevice(func(device gfx.Device) {
		for _, descriptor := range []gfx.SamplerDescriptor{{}, linear, {Compare: gfx.CompareFunctionLess}} {
			sampler, err := device.CreateSampler(descriptor)
			if err != nil {
				t.Errorf("CreateSampler answered %v for %+v", err, descriptor)
				continue
			}
			device.ReleaseSampler(sampler)
		}
	})
	if logged := h.takeLogged(); len(logged) != 0 {
		t.Errorf("valid samplers logged %v", logged)
	}

	nearest := linear
	nearest.MagFilter = gfx.FilterModeNearest
	h.readDevice(func(device gfx.Device) {
		if _, err := device.CreateSampler(nearest); err != nil {
			t.Errorf("CreateSampler answered %v, want the validation error logged", err)
		}
	})
	if logged := h.takeLogged(); len(logged) != 1 {
		t.Errorf("an anisotropic sampler magnifying the nearest texel, which WebGPU forbids, logged %v, want one error", logged)
	}
}

func TestAnOcclusionQuerySetIsCreatedAndReleased(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		querySet, err := device.CreateQuerySet(gfx.QuerySetDescriptor{Type: gfx.QueryTypeOcclusion, Count: 4})
		if err != nil {
			t.Errorf("CreateQuerySet answered %v", err)
			return
		}
		device.ReleaseQuerySet(querySet)
	})
}

// TestWhatTheDeviceStillHoldsGoesWithIt leaves a buffer mapping, a texture,
// its view, a sampler, a query set, shader modules, a bind group, its layout
// and pipelines over the layouts reflected to the device's release.
func TestWhatTheDeviceStillHoldsGoesWithIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		mapWrittenBuffer(t, device, []byte("left to the quit"))
		texture := createTexture(t, device, 4)
		if _, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{}); err != nil {
			t.Errorf("CreateTextureView answered %v", err)
		}
		if _, err := device.CreateSampler(gfx.SamplerDescriptor{}); err != nil {
			t.Errorf("CreateSampler answered %v", err)
		}
		if _, err := device.CreateQuerySet(gfx.QuerySetDescriptor{Type: gfx.QueryTypeOcclusion, Count: 1}); err != nil {
			t.Errorf("CreateQuerySet answered %v", err)
		}
		entries, _ := createSampledResources(t, device)
		layout, err := device.CreateBindGroupLayout(sampledLayout)
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries}); err != nil {
			t.Errorf("CreateBindGroup answered %v", err)
		}
		triangle, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: triangleWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
			Vertex:   gfx.VertexState{Module: triangle},
			Fragment: gfx.FragmentState{Module: triangle, Targets: []gfx.ColorTargetState{{Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll}}},
		}); err != nil {
			t.Errorf("CreateRenderPipeline answered %v", err)
		}
		squares, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: squaresWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: squares}); err != nil {
			t.Errorf("CreateComputePipeline answered %v", err)
		}
	})
	if !h.quit() {
		t.Error("the kernel did not quit in 5s")
	}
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

// createTexture creates an RGBA8Unorm texture side texels square, which can
// be written, sampled, drawn to and copied from, leaving its mip level and
// sample counts zero, which mean one.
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
