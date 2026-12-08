# gfx

`github.com/dvoyni/cog/plugins/gfx` is the GPU as a Cog kernel sees it: a
super-thin mirror of wgpu, in its own types, that draws one frame per beat of
the render track. It depends on nothing but [kernel](../../kernel),
[metronome](../metronome) and [platform](../platform). A backend implements
it: the [wgpunative](../wgpunative) plugin over wgpu-native, or the
recording adapter, the plugin `gfx/recording` in its `recording` package,
for tests and a server that draws nothing. It knows nothing of
materials, scenes or the ECS.

Status: being built. Every declaration is in this module. The device comes
up in `Start` and is released by a task scheduled as platform stops, every resource
is created and released, query sets on wgpunative, a pipeline with a zero
layout getting the
layouts the backend reflects created as explicit ones, pipeline
creation checking the vertex buffers against the shader's inputs and the
pipeline against the device's limits, `ShaderModuleBindings` answering a
module's bindings by name as the backend reflects them,
`ShaderModuleEntryPoints` its entry points with their stages and
`ShaderModuleVertexInputs` a vertex entry point's inputs, each
window's surface is created when it opens, configured before its first
acquire and again once resized or `RequestSurface` changes the request, skipped while hidden or zero-size, and
released after the last present when it closes, and each render beat
acquires every window's framebuffer, handling each acquire status as
the design says, publishes `DrawEvent`, submits the
frame's encoders in submit order and presents, handling each present status
as the acquire's, writes reach the
backend, and buffers map asynchronously, `BufferMappedEvent` published
from the poll that finds a map resolved or failed, the failure's error
logged, and the device's release unmaps and releases the buffers of the
maps still pending, and a capture requested on a configured window of an 8-bit
format is taken from the frame acquired after the request, copied out
after every submit order
and delivered by `CapturedEvent`, its buffer released after the
publication, and `ReadCapture` answers its picture,
and a device loss from any backend call is logged and published once, no
call reaching the backend after it, every call with an error answering
`ErrDeviceLost`, `PreprocessShader` aside, and the frame in flight skipping its submit and present,
the maps and captures pending at it publishing failures, and the next
beat recovers instead of drawing, every object recreated under its old
handle, those released while an object made from them is held too, every
surface marked and `DeviceRecoveredEvent` published, a
recovery that fails logged once and retried at most once a second, and
`DrawEvent` carries `AcquireWait` and `GPULatency`, read from
metronome's clock;
the recording adapter rejects a handle missing at its index, a
resource without its usage, a misaligned write, copy or clear, a broken
pass sequence and any query set, reports every feature but timestamp
queries, which `EnableTimestamps` gives it, keeping timestamp query sets
and writing each pass's timestamps a tick apart for each of its commands,
and its buffers hold the bytes written, copied and cleared,
which its own maps read, and answers a pipeline's reflection with the
layouts a test queues, a vertex entry point's with its inputs, a
module's named reflection with the bindings and entry points a test
queues, and a
shader's preprocessing with the file's text as it is, and, its recording
disabled, keeps no call and allocates nothing in a warm frame.
What remains is on the [gfx map](https://github.com/dvoyni/cog/issues/608).

## Shape

- **`BackendSocket`** is the backend seam, wgpu's instance mirrored, taking
  exactly one binding; a kernel with none panics in `Spawn`.
- **`Device`** is the GPU as every job shares it, read with
  `kernel.Read[gfx.Device]`: creating and releasing resources, writing and
  mapping them, recording and submitting. Every operation is one of its
  methods. Under the write lock, **`ElevateDeviceAccess`** gives the
  **`ExclusiveDevice`**, for `WaitIdle` and `RequestSurface`.
- **Handles** (`Buffer`, `Texture`, `TextureView`, `Sampler`,
  `ShaderModule`, `BindGroupLayout`, `BindGroup`, `PipelineLayout`,
  `RenderPipeline`, `ComputePipeline`, `QuerySet`) are pointer-free and
  generational; zero is none, and a stale one answers `ErrReleased`. They
  survive a device loss.
- **`RenderEvent`** is the beat of the render track the application declares;
  gfx's handler on it draws the frame. **`DrawEvent`** is published inside
  it once the frame's framebuffers are acquired, carrying the **`Frame`** to
  record into, `Ready`, and two timing signals, `AcquireWait` and
  `GPULatency`.
- **`Device.Encoder(frame, order, label)`** answers a frame's encoder at a
  **`SubmitOrder`**, labelled; gfx finishes them and submits them sorted by order.
  **`Device.Framebuffer(frame, window)`** answers a window's framebuffer
  view. **`CreateCommandEncoder`** answers a standalone encoder its owner
  finishes and submits.
- **`SurfaceRequest`** is what every window's surface is configured with:
  `BGRA8Unorm`, or the first format a surface lacking it offers, and Fifo
  unless asked otherwise.
- **`MapBuffer`**, **`BufferMappedEvent`**, **`RequestCapture`**,
  **`WithdrawCapture`**, **`CapturedEvent`** and **`ReadCapture`** are
  readback and capture, asynchronous, delivered by events.
- **`DeviceLostEvent`** and **`DeviceRecoveredEvent`** frame a device loss:
  gfx recreates every object in place, and owners refill their contents.
- **`PreprocessShader`** has the backend handle a WGSL file's directives,
  defined with `ShaderDefine`s; a shader it refuses answers an
  `ErrShaderSource`. wgpunative's preprocessor is `libs/wgsl/preprocessor`.

## Kernel surface

- **Resources it installs:**
  - `Device`: the GPU, read under its read lock, elevated under its write
    lock.
  - `Tasks`: the surface tasks, the device's release and its recovery, for
    a backend's plugin to pin to the main thread where its platform needs
    that; gfx pins none and schedules them itself. `ReleaseOpenSurfaces`
    and then `ReleaseDevice` among them are what `Handlers.Release`
    schedules on `platform.ReleaseNativeHandlesEvent`, to
    release the surfaces of the windows still open, then the device, the
    adapter and the instance, before any `Destroy`; `RecoverDevice` is what
    `Draw` schedules in place of a frame after a loss, pinned by a backend
    whose device replacement touches main-thread state.
  - `Handlers`: `Draw`, `Release`, `CreateSurface`, `ResizeSurface`,
    `ReleaseSurface` and `ChangeSurface`, to order handlers around.
- **Resources it reads from other plugins:** `*platform.WindowManager`, for
  windows' native handles, framebuffer sizes, whether they are hidden, and
  whether they are still open at the present;
  `metronome.Clock`, in its `Init`, to make the stopwatches `DrawEvent`'s
  timing signals are measured by.
- **Events it publishes:** `DrawEvent`, inside its `RenderEvent` handler;
  `BufferMappedEvent` and `CapturedEvent`, from the job that finds them
  resolved; `DeviceLostEvent` and `DeviceRecoveredEvent`.
- **Events it subscribes to:** `RenderEvent` (`Handlers.Draw`), which draws
  the frame; `platform.ReleaseNativeHandlesEvent` (`Release`), which
  schedules `Tasks.ReleaseOpenSurfaces` and `Tasks.ReleaseDevice` before the
  window system stops; `platform.WindowOpenedEvent` (`CreateSurface`),
  `platform.ResizeEvent` (`ResizeSurface`), `platform.WindowClosedEvent`
  (`ReleaseSurface`) and `platform.NativeHandleEvent` (`ChangeSurface`),
  which keep a surface per window while it has a native handle.
- **Sockets it declares:** `BackendSocket`, required and exclusive, for the
  backend.
- **Sockets it binds:** none.

gfx requires platform and metronome, listed before it, and checks them
with `Dependencies`: it makes its stopwatches from metronome's `Clock`. A plugin that reads `Handlers` or
`Tasks` in its `Init` is listed after gfx: the backend's plugin, which binds
`BackendSocket` and pins the tasks its platform needs on the main thread,
goes after gfx for that.

## Wiring

```go
supervisor.Spawn(map[kernel.PluginName]any{
	metronome.PluginName: &metronome.Config{Tracks: []metronome.Track{
		metronome.NewTrack[gfx.RenderEvent]("render", vsync), // MaxInFlight 1, MinInterval 1/240 s
	}},
}, workerCount,
	platform.NewPlugin(),
	metronome.NewPlugin(),
	input.NewPlugin(),
	gfx.NewPlugin(),
	host.NewPlugin(), // binds platform's and input's seams
	wgpunative.NewPlugin(),     // binds gfx.BackendSocket, pins gfx.Tasks
	game.NewPlugin(), // subscribes to gfx.DrawEvent
)
```

A game records a frame from a task scheduled after `e.Ready`, with the event
as its arg, and joins it into its out dependency:

```go
func (p *game) Init(c *kernel.Configurator, _ any) error {
	record := c.RegisterTask2(recordScene)
	c.Subscribe(func(k *kernel.Kernel, ex *kernel.Executor, in kernel.JobHandle, e gfx.DrawEvent) (gfx.DrawEvent, kernel.JobHandle) {
		return e, ex.Join(in, ex.Schedule(record, e, e.Ready).Handle())
	})
	return nil
}

func recordScene(k *kernel.Kernel, e gfx.DrawEvent, device kernel.Read[gfx.Device], scene kernel.Read[*Scene]) kernel.NoResult {
	encoder, err := device.Get().Encoder(e.Frame, orderScene, "scene")
	if err != nil {
		k.Logger().LogErr(err)
		return kernel.NoResult{}
	}
	pass := encoder.BeginRenderPass(gfx.RenderPassDescriptor{
		ColorAttachments: []gfx.RenderPassColorAttachment{{
			View:    device.Get().Framebuffer(e.Frame, scene.Get().Window),
			LoadOp:  gfx.LoadOpClear,
			StoreOp: gfx.StoreOpStore,
		}},
	})
	pass.SetPipeline(scene.Get().Pipeline)
	pass.Draw(gfx.DrawArgs{VertexCount: 3, InstanceCount: 1})
	pass.End()
	return kernel.NoResult{}
}
```

Shader modules and pipelines are slow to create: a game creates them from a
task of its own under `kernel.Read[gfx.Device]`, at load or in the
background, never from a frame's recording.

See [docs/README.md](docs/README.md) for the guide, and
[docs/design.md](docs/design.md) for the design and why it is this way.
