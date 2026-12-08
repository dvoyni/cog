//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"errors"
	"reflect"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// loggerPlugin keeps the kernel's Logger from its Init, and is the
// supervisor's log handler, keeping each error logged.
type loggerPlugin struct {
	logger *kernel.Logger
	mutex  sync.Mutex
	logged []error
}

func (*loggerPlugin) Name() kernel.PluginName                    { return "logger" }
func (*loggerPlugin) Dependencies() []kernel.PluginName          { return nil }
func (l *loggerPlugin) Init(c *kernel.Configurator, _ any) error { l.logger = c.Logger(); return nil }
func (*loggerPlugin) Start(*kernel.Kernel) error                 { return nil }
func (*loggerPlugin) Stop(*kernel.Kernel) error                  { return nil }
func (*loggerPlugin) Destroy() error                             { return nil }
func (*loggerPlugin) LogWarn(kernel.KernelID, string, ...any)    {}
func (*loggerPlugin) LogDebug(kernel.KernelID, string, ...any)   {}
func (l *loggerPlugin) LogErr(_ kernel.KernelID, err error) {
	l.mutex.Lock()
	defer l.mutex.Unlock()
	l.logged = append(l.logged, err)
}

// takeLogged answers the errors logged since the last call.
func (l *loggerPlugin) takeLogged() []error {
	l.mutex.Lock()
	defer l.mutex.Unlock()
	logged := l.logged
	l.logged = nil
	return logged
}

// newDevice answers gfx's backend device on this machine's adapter, through
// the plugin's instance and adapter as gfx's Start requests them, with the
// defaults' limits, and the log its uncaptured errors go to, failing the test
// on an error left in it. It skips where wgpu-native finds no adapter.
func newDevice(t *testing.T) (*device, *loggerPlugin) {
	t.Helper()
	if err := NewPlugin().loadLibrary(); err != nil {
		t.Fatal(err)
	}
	log := &loggerPlugin{}
	supervisor := kernel.NewSupervisor(log)
	t.Cleanup(supervisor.Terminate)
	if _, err := supervisor.Spawn(nil, 1, log); err != nil {
		t.Fatal(err)
	}
	socket := instance{plugin: &Plugin{logger: log.logger}}
	adapter, err := socket.RequestAdapter(gfx.RequestAdapterOptions{})
	if errors.Is(err, ErrNoAdapter) {
		socket.Release()
		t.Skip(err)
	}
	if err != nil {
		t.Fatal(err)
	}
	backend, err := adapter.RequestDevice(gfx.DeviceDescriptor{RequiredLimits: gfx.DefaultLimits()})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() {
		backend.Release()
		adapter.Release()
		socket.Release()
		for _, err := range log.takeLogged() {
			t.Errorf("logged %v", err)
		}
	})
	return backend.(*device), log
}

// finishedCommandBuffer answers a command buffer of d that records nothing,
// as gfx's encoders are to answer them.
func finishedCommandBuffer(d *device) gfx.CommandBuffer {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	encoder := d.caller.DeviceCreateCommandEncoder(d.handle, nil)
	defer d.caller.CommandEncoderRelease(encoder)
	return commandBuffer{device: d, handle: d.caller.CommandEncoderFinish(encoder, nil)}
}

// pollUntil polls d until it answers index or later, and answers what it
// last answered, giving up after 5s.
func pollUntil(d *device, index uint64) uint64 {
	deadline := time.Now().Add(5 * time.Second)
	completed := d.Poll()
	for completed < index && time.Now().Before(deadline) {
		time.Sleep(time.Millisecond)
		completed = d.Poll()
	}
	return completed
}

func TestASubmittedCommandBuffersIndexIsAnsweredByPollOnceFinished(t *testing.T) {
	d, _ := newDevice(t)

	if completed := d.Poll(); completed != 0 {
		t.Errorf("Poll answered %d before any submit, want 0", completed)
	}
	for want := uint64(1); want <= 3; want++ {
		index, err := d.Submit(finishedCommandBuffer(d))
		if err != nil || index != want {
			t.Fatalf("submit %d answered %d, %v, want the index %d", want, index, err, want)
		}
		if completed := pollUntil(d, index); completed != index {
			t.Errorf("Poll answered %d after submit %d finished, want %d", completed, index, index)
		}
	}
}

func TestAnEmptySubmitIsCountedAndWaitIdleFinishesEverySubmit(t *testing.T) {
	d, _ := newDevice(t)

	for want := uint64(1); want <= 2; want++ {
		if index, err := d.Submit(); err != nil || index != want {
			t.Fatalf("empty submit %d answered %d, %v, want the index %d", want, index, err, want)
		}
	}
	if err := d.WaitIdle(); err != nil {
		t.Fatalf("WaitIdle answered %v", err)
	}
	if completed := d.Poll(); completed != 2 {
		t.Errorf("Poll answered %d after WaitIdle, want 2", completed)
	}
}

func TestAValidationErrorIsLoggedWithItsMessageAndTheCallAnswersNil(t *testing.T) {
	d, log := newDevice(t)

	var invalid gfx.Buffer
	if err := d.CreateBuffer(invalid, gfx.BufferDescriptor{Size: 256, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagStorage}); err != nil {
		t.Errorf("CreateBuffer answered %v, want nil, its error logged", err)
	}
	d.ReleaseBuffer(invalid)

	logged := log.takeLogged()
	if len(logged) != 1 || !strings.HasPrefix(logged[0].Error(), "wgpunative: validation error: ") || len(logged[0].Error()) == len("wgpunative: validation error: ") {
		t.Errorf("logged %v, want one validation error with its message", logged)
	}
}

func TestEveryGfxLimitHasANamesakeInWgpuLimitsAndRoundTrips(t *testing.T) {
	native := reflect.TypeFor[wgpu.Limits]()
	for field := range reflect.TypeFor[gfx.Limits]().Fields() {
		if namesake, found := native.FieldByName(field.Name); !found || namesake.Type.Kind() != field.Type.Kind() {
			t.Errorf("gfx.Limits.%s, a %v, has no namesake of its kind in wgpu.Limits", field.Name, field.Type)
		}
	}
	limits := gfx.DefaultLimits()
	converted := nativeLimits(limits)
	if back := gfxLimits(&converted); back != limits {
		t.Errorf("the defaults came back from wgpu.Limits as %+v, want %+v", back, limits)
	}
	if converted.MaxImmediateSize != wgpu.LimitU32Undefined {
		t.Errorf("MaxImmediateSize, which gfx lacks, was set to %d, want undefined", converted.MaxImmediateSize)
	}
}

// TestEveryResourceCallOfALostDeviceAnswersErrDeviceLost latches the loss as
// the device-lost callback does, since no loss can be caused on every
// system.
func TestEveryResourceCallOfALostDeviceAnswersErrDeviceLost(t *testing.T) {
	d, _ := newDevice(t)
	var buffer gfx.Buffer
	var texture gfx.Texture
	if err := d.CreateBuffer(buffer, gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagMapRead | gfx.BufferUsageFlagCopyDst}); err != nil {
		t.Fatalf("CreateBuffer answered %v before the loss", err)
	}
	descriptor := gfx.TextureDescriptor{Size: gfx.Extent3D{Width: 4, Height: 4}, Format: gfx.TextureFormatRGBA8Unorm, Usage: gfx.TextureUsageFlagCopyDst}
	if err := d.CreateTexture(texture, descriptor); err != nil {
		t.Fatalf("CreateTexture answered %v before the loss", err)
	}
	d.lost.Store(true)

	_, statusErr := d.MapStatus(buffer)
	_, rangeErr := d.MappedRange(buffer, 0, 16)
	for call, err := range map[string]error{
		"CreateBuffer":          d.CreateBuffer(buffer, gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagCopyDst}),
		"WriteBuffer":           d.WriteBuffer(buffer, 0, make([]byte, 16)),
		"MapBuffer":             d.MapBuffer(buffer, gfx.MapModeRead, 0, 16),
		"MapStatus":             statusErr,
		"MappedRange":           rangeErr,
		"UnmapBuffer":           d.UnmapBuffer(buffer),
		"CreateTexture":         d.CreateTexture(texture, descriptor),
		"CreateTextureView":     d.CreateTextureView(gfx.TextureView{}, texture, gfx.TextureViewDescriptor{}),
		"WriteTexture":          d.WriteTexture(gfx.ImageCopyTexture{Texture: texture}, make([]byte, 64), gfx.ImageDataLayout{BytesPerRow: 16}, gfx.Extent3D{Width: 4, Height: 1, DepthOrArrayLayers: 1}),
		"CreateSampler":         d.CreateSampler(gfx.Sampler{}, gfx.SamplerDescriptor{}),
		"CreateQuerySet":        d.CreateQuerySet(gfx.QuerySet{}, gfx.QuerySetDescriptor{Count: 1}),
		"CreateShaderModule":    d.CreateShaderModule(gfx.ShaderModule{}, gfx.ShaderModuleDescriptor{WGSL: "@compute @workgroup_size(1) fn main() {}"}),
		"CreateBindGroupLayout": d.CreateBindGroupLayout(gfx.BindGroupLayout{}, gfx.BindGroupLayoutDescriptor{}),
		"CreateBindGroup":       d.CreateBindGroup(gfx.BindGroup{}, gfx.BindGroupDescriptor{}),
		"CreatePipelineLayout":  d.CreatePipelineLayout(gfx.PipelineLayout{}, gfx.PipelineLayoutDescriptor{}),
		"CreateRenderPipeline":  d.CreateRenderPipeline(gfx.RenderPipeline{}, gfx.RenderPipelineDescriptor{}),
		"CreateComputePipeline": d.CreateComputePipeline(gfx.ComputePipeline{}, gfx.ComputePipelineDescriptor{}),
	} {
		if !errors.Is(err, gfx.ErrDeviceLost) {
			t.Errorf("%s answered %v on a lost device, want %v", call, err, gfx.ErrDeviceLost)
		}
	}
}
