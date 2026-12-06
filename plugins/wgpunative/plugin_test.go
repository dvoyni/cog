//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"bytes"
	"errors"
	"fmt"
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
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/wgpunative"
	redist "github.com/dvoyni/cog/redist/wgpunative"
)

// readEvent runs the harness's read under the Device's read lock.
type readEvent struct{}

// writeEvent runs the harness's write under the Device's write lock.
type writeEvent struct{}

// harness spawns a kernel of metronome, platform, gfx, wgpunative and itself,
// runs a function over the Device under its read or write lock, draws frames,
// counting each DrawEvent, and quits the kernel, ticking the main thread,
// failing the test on every error logged.
type harness struct {
	t          *testing.T
	supervisor *kernel.Supervisor
	kernel     *kernel.Kernel
	read       func(device gfx.Device)
	write      func(device gfx.ExclusiveDevice)
	quitted    bool
	// mutex guards logged, the errors the kernel logged, drawn, how many
	// DrawEvents gfx published, and mapped, the BufferMappedEvents it
	// published not yet awaited.
	mutex  sync.Mutex
	logged []error
	drawn  int
	mapped []gfx.BufferMappedEvent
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

// spawn spawns the kernel with gfx's and wgpunative's configs, and answers
// Spawn's error.
func (h *harness) spawn(gfxConfig *gfx.Config, config *wgpunative.Config) error {
	configs := map[kernel.PluginName]any{gfx.PluginName: gfxConfig, wgpunative.PluginName: config}
	id, err := h.supervisor.Spawn(configs, 2, metronome.NewPlugin(), platform.NewPlugin(), gfx.NewPlugin(), wgpunative.NewPlugin(), h)
	h.kernel = h.supervisor.GetKernel(id)
	return err
}

// mustSpawn spawns as spawn does, skips the test where wgpu-native finds no
// adapter, and fails it on another error.
func (h *harness) mustSpawn(gfxConfig *gfx.Config, config *wgpunative.Config) {
	h.t.Helper()
	err := h.spawn(gfxConfig, config)
	if errors.Is(err, wgpunative.ErrNoAdapter) {
		h.t.Skip(err)
	}
	if err != nil {
		h.t.Fatal(err)
	}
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
	_, out := h.kernel.Publish(event)
	signal := kernel.NewSignal()
	h.kernel.Notify(signal, out)
	if !h.tickUntil(signal.C()) {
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

// quit quits the supervisor, ticking the main thread until it is done, and
// answers whether that took 5s or less.
func (h *harness) quit() bool {
	h.quitted = true
	h.supervisor.Quit()
	return h.tickUntil(h.supervisor.Done())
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

func (*harness) Dependencies() []kernel.PluginName { return []kernel.PluginName{gfx.PluginName} }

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
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.drawn++
		h.mutex.Unlock()
		return event, in
	})
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, event gfx.BufferMappedEvent) (gfx.BufferMappedEvent, kernel.JobHandle) {
		h.mutex.Lock()
		h.mapped = append(h.mapped, event)
		h.mutex.Unlock()
		return event, in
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
// wgpu-native would abort the process on.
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
		for _, outside := range []struct{ offset, size uint64 }{{0, 8}, {8, 24}, {16, 16}, {12, 4}, {8, 6}} {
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
// its view, a sampler and a query set to the device's release.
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
