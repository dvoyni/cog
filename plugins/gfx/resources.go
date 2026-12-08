package gfx

import (
	"io/fs"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/platform"
)

// Tasks is the resource holding gfx's surface tasks, its device's release
// and its recovery, for a backend's plugin, listed after gfx, to pin to the
// main thread where its platform needs that:
//
//	tasks, _ := configurator.Resource[gfx.Tasks]()
//	configurator.PinToMainThread(tasks.AcquireFramebuffers)
//
// gfx pins none of them, and schedules them itself; no one else may.
type Tasks struct {
	// CreateSurface creates the surface of a window opened, or given a new
	// native handle.
	CreateSurface *kernel.Task[platform.Window, kernel.NoResult]
	// ReleaseSurface releases the surface of a window closed, or whose native
	// handle went empty.
	ReleaseSurface *kernel.Task[platform.Window, kernel.NoResult]
	// ConfigureSurfaces configures the surfaces marked for it, before an
	// acquire.
	ConfigureSurfaces *kernel.Task[kernel.NoArg, kernel.NoResult]
	// AcquireFramebuffers acquires a frame's framebuffers.
	AcquireFramebuffers *kernel.Task[Frame, kernel.NoResult]
	// PresentFramebuffers presents a frame's framebuffers, skipping windows
	// platform no longer has open.
	PresentFramebuffers *kernel.Task[Frame, kernel.NoResult]
	// ReleaseOpenSurfaces releases the surfaces of the windows still open
	// at teardown, after the last present: Handlers.Release schedules it on
	// platform.ReleaseNativeHandlesEvent, and the kernel runs it before any
	// Destroy.
	ReleaseOpenSurfaces *kernel.Task[kernel.NoArg, kernel.NoResult]
	// ReleaseDevice releases the device at teardown, after
	// ReleaseOpenSurfaces: the buffers of the maps still pending, unmapped,
	// then the backend device, the adapter and the instance. Handlers.Release
	// schedules it under the write lock, and the kernel runs it before any
	// Destroy, so a backend pins it when its instance must be released on
	// the main thread, as wgpunative does.
	ReleaseDevice *kernel.Task[kernel.NoArg, kernel.NoResult]
	// RecoverDevice recovers a lost device in place of a beat's frame: Draw
	// schedules it under the write lock after the last present. It replaces
	// the backend device and creates every object again on it, so a backend
	// pins it when its device replacement touches state its platform keeps
	// on the main thread, as wgpunative does.
	RecoverDevice *kernel.Task[metronome.Beat, kernel.NoResult]
}

// Handlers is the resource holding every event handler gfx subscribes, so a
// plugin listed after gfx orders its own around them with
// configurator.OrderSubscriptions.
type Handlers struct {
	// Draw handles RenderEvent. After a device loss it schedules the recovery
	// under the write lock instead of a frame, and returns it. Otherwise it
	// schedules a configure of the surfaces marked for it, under the write
	// lock, then the acquire, each after the last present; publishes
	// DrawEvent; and schedules the flush and the present after the nested
	// publication's out dependency, which it returns.
	Draw kernel.Sub[RenderEvent]
	// Release handles platform.ReleaseNativeHandlesEvent, which platform's
	// Stop publishes: it schedules Tasks.ReleaseOpenSurfaces after the last
	// present, then Tasks.ReleaseDevice, and returns the device's release,
	// so the window system stops after it.
	Release kernel.Sub[platform.ReleaseNativeHandlesEvent]
	// CreateSurface handles platform.WindowOpenedEvent: it schedules the
	// creation of the window's surface, which marks it for configuring, and
	// which a window opened with an empty native handle skips.
	CreateSurface kernel.Sub[platform.WindowOpenedEvent]
	// ResizeSurface handles platform.ResizeEvent: it marks the window's
	// surface for configuring at its new framebuffer size, and schedules
	// nothing.
	ResizeSurface kernel.Sub[platform.ResizeEvent]
	// ReleaseSurface handles platform.WindowClosedEvent: it schedules the
	// release of the window's surface after the last present.
	ReleaseSurface kernel.Sub[platform.WindowClosedEvent]
	// ChangeSurface handles platform.NativeHandleEvent: on an empty handle it
	// schedules the release of the window's surface after the last present,
	// so a frame in flight is presented first, and returns it, so platform
	// lets the handle go after it; on another it schedules the creation of
	// the window's surface from it.
	ChangeSurface kernel.Sub[platform.NativeHandleEvent]
}

// Device is the resource of the GPU as every job shares it, read with
// kernel.Read[gfx.Device]: creating and releasing resources, writing them,
// recording and submitting. Jobs holding the read lock use it at once.
// Methods that answer an error answer ErrReleased for a released handle, and
// a second release logs ErrReleased and does nothing.
type Device interface {
	// Features answers the features the device was created with.
	Features() FeatureFlags
	// Limits answers the limits the device was created with.
	Limits() Limits
	// AdapterInfo answers what GPU the device runs on.
	AdapterInfo() AdapterInfo

	CreateBuffer(descriptor BufferDescriptor) (Buffer, error)
	ReleaseBuffer(buffer Buffer)
	// BufferDescriptor answers the descriptor buffer was created with, or the
	// zero descriptor once it is released.
	BufferDescriptor(buffer Buffer) BufferDescriptor

	CreateTexture(descriptor TextureDescriptor) (Texture, error)
	ReleaseTexture(texture Texture)
	// TextureDescriptor answers a copy of the descriptor texture was created
	// with, or the zero descriptor once it is released.
	TextureDescriptor(texture Texture) TextureDescriptor

	CreateTextureView(texture Texture, descriptor TextureViewDescriptor) (TextureView, error)
	ReleaseTextureView(view TextureView)
	// TextureViewTexture answers the texture view is of.
	TextureViewTexture(view TextureView) Texture

	CreateSampler(descriptor SamplerDescriptor) (Sampler, error)
	ReleaseSampler(sampler Sampler)

	// CreateQuerySet creates a query set; it answers ErrQuerySetsUnavailable
	// and the zero query set on a backend that keeps none.
	CreateQuerySet(descriptor QuerySetDescriptor) (QuerySet, error)
	ReleaseQuerySet(querySet QuerySet)
	// TimestampPeriod answers the nanoseconds of one timestamp tick.
	TimestampPeriod() float32

	// PreprocessShader answers the final WGSL of the shader at path in files,
	// defined with defines, for CreateShaderModule: the backend handles its
	// directives (#include, #define, #const and #if) and answers an
	// ErrShaderSource for a shader it refuses. A task calls it holding the
	// read locks of Device and of the platform.FS it hands it. It is the
	// instance's work, so it goes on through a device loss.
	PreprocessShader(files fs.FS, path string, defines []ShaderDefine) (string, error)
	// CreateShaderModule compiles the module, which the backend reflects
	// once for the "auto" layouts of the pipelines made from it; invalid
	// WGSL answers the backend's error. Like the pipeline creations, it is
	// slow and synchronous: a game calls it from a task of its own,
	// scheduled anywhere, never from a frame's recording.
	CreateShaderModule(descriptor ShaderModuleDescriptor) (ShaderModule, error)
	ReleaseShaderModule(module ShaderModule)
	// ShaderModuleBindings answers every binding module declares, those no
	// entry point uses included, in the order it declares them, as the
	// backend reflected them at the module's creation: each one's name,
	// group, number and kind, a buffer struct's members, and the entry
	// points that use it. It is for a caller that builds explicit layouts
	// and binds values by name, as render does. The slices answered are the
	// caller's to keep.
	ShaderModuleBindings(module ShaderModule) ([]ShaderBinding, error)
	// ShaderModuleEntryPoints answers every entry point module declares, in
	// the order it declares them, as the backend reflected them at the
	// module's creation: each one's name and stage. It is for a caller that
	// describes a module whole, as render checks a material's entry points. The
	// slice answered is the caller's to keep.
	ShaderModuleEntryPoints(module ShaderModule) ([]ShaderEntryPoint, error)
	// ShaderModuleVertexInputs answers the inputs module's vertex entry point
	// named entryPoint reads at a location, builtins aside, as the backend
	// reflected them at the module's creation; an empty entryPoint is the
	// module's one vertex entry point. They are what CreateRenderPipeline
	// checks a pipeline's vertex buffers against. The slice answered is the
	// caller's to keep.
	ShaderModuleVertexInputs(module ShaderModule, entryPoint string) ([]VertexInput, error)

	CreateBindGroupLayout(descriptor BindGroupLayoutDescriptor) (BindGroupLayout, error)
	ReleaseBindGroupLayout(layout BindGroupLayout)

	CreateBindGroup(descriptor BindGroupDescriptor) (BindGroup, error)
	ReleaseBindGroup(group BindGroup)

	// CreatePipelineLayout creates a pipeline layout of its groups' layouts,
	// checked first against the device's limits as a pipeline's layout is: a
	// layout past one answers ErrLimitExceeded, naming the limit, and creates
	// nothing, as WebGPU's createPipelineLayout refuses it.
	CreatePipelineLayout(descriptor PipelineLayoutDescriptor) (PipelineLayout, error)
	ReleasePipelineLayout(layout PipelineLayout)

	// CreateRenderPipeline creates a pipeline, synchronously, from a task
	// off the frame. Each call answers its own handle; sharing pipelines of
	// one descriptor is the caller's. A compile holds the read lock, so a
	// surface configure, and the frame behind it, waits for it; and a burst
	// of compiles can take every worker from a frame's recording, so a game
	// bounds how many run at once. The backend caches pipelines on disk where
	// it can (Vulkan, DX12), outside platform's FS; gfx adds no cache. Vertex
	// buffers that do not feed the vertex shader's inputs answer
	// ErrVertexMismatch, and a layout or vertex buffers past Limits
	// ErrLimitExceeded, each naming what failed.
	CreateRenderPipeline(descriptor RenderPipelineDescriptor) (RenderPipeline, error)
	ReleaseRenderPipeline(pipeline RenderPipeline)
	// RenderPipelineBindGroupLayout answers the layout of group in
	// pipeline's layout: for a pipeline created "auto", one gfx created
	// from the backend's reflection, which pipeline owns and its release
	// releases. The zero layout when pipeline is stale or group past its
	// last.
	RenderPipelineBindGroupLayout(pipeline RenderPipeline, group uint32) BindGroupLayout

	// CreateComputePipeline creates a pipeline as CreateRenderPipeline does,
	// its layout checked against Limits.
	CreateComputePipeline(descriptor ComputePipelineDescriptor) (ComputePipeline, error)
	ReleaseComputePipeline(pipeline ComputePipeline)
	// ComputePipelineBindGroupLayout answers the layout of group in
	// pipeline's layout, as RenderPipelineBindGroupLayout does.
	ComputePipelineBindGroupLayout(pipeline ComputePipeline, group uint32) BindGroupLayout

	// WriteBuffer writes data into buffer at offset; offset and length are
	// multiples of 4. It is the upload path: data is copied out before it
	// returns, so the caller's slice is free at once, and lands before every
	// command buffer of the next submit, whichever frame or standalone
	// encoder that submit carries, so two writes to one region in a frame
	// leave the last for the whole frame. Each call takes the backend's queue
	// lock: write a task's whole region once, not once per draw.
	WriteBuffer(buffer Buffer, offset uint64, data []byte) error
	// WriteTexture writes data, laid out as layout, into the size region at
	// destination. As WriteBuffer's, data is copied out before it returns
	// and lands before every command buffer of the next submit.
	WriteTexture(destination ImageCopyTexture, data []byte, layout ImageDataLayout, size Extent3D) error

	// Encoder answers frame's encoder at order, labelled label for the
	// backend's tools, which gfx's flush finishes and submits sorted by
	// order; an encoder whose Finish fails goes to LogErr and is dropped, and
	// the rest are submitted. Take one per task that records in parallel,
	// not one per draw. An order already handed out in frame answers
	// ErrOrderTaken, and a frame flushed or presented ErrFrameFlushed, each
	// with an encoder that records into nothing.
	Encoder(frame Frame, order SubmitOrder, label string) (CommandEncoder, error)
	// Framebuffer answers the view of window's framebuffer in frame, until
	// frame is presented, or the zero view when frame acquired none for it
	// (minimized, hidden, or not open) or is presented. TextureViewTexture
	// answers its texture, described by the surface's configuration.
	Framebuffer(frame Frame, window platform.Window) TextureView
	// SurfaceConfiguration answers what window's surface is configured
	// with, for pipelines to target its format; false when it has none:
	// hidden, a zero framebuffer, or not yet configured.
	SurfaceConfiguration(window platform.Window) (SurfaceConfiguration, bool)

	// CreateCommandEncoder answers an encoder outside any frame, for its
	// owner to finish and submit.
	CreateCommandEncoder(descriptor CommandEncoderDescriptor) (StandaloneCommandEncoder, error)
	// Submit submits command buffers from standalone encoders, in order.
	Submit(buffers ...CommandBuffer) error

	// MapBuffer starts mapping buffer's range for mode, and returns at once;
	// BufferMappedEvent says when it resolved. There is no blocking map: it
	// would wait for the whole device to go idle. A kernel with no frames
	// running calls Poll from the job that maps.
	MapBuffer(buffer Buffer, mode MapMode, offset, size uint64) error
	// MappedRange answers the mapped bytes of buffer's range, valid until
	// UnmapBuffer; offset is a multiple of 8 and size of 4.
	MappedRange(buffer Buffer, offset, size uint64) ([]byte, error)
	// UnmapBuffer ends buffer's map. A map ended before it resolves, by
	// UnmapBuffer or ReleaseBuffer, publishes no BufferMappedEvent.
	UnmapBuffer(buffer Buffer) error
	// Poll resolves the maps whose submits have finished, without waiting,
	// publishing their events from the calling job, MapStatusFailed for one
	// the backend fails, its error going to LogErr; every submit, and every
	// frame's flush, polls too. Maps still pending at shutdown publish
	// nothing: Destroy unmaps and releases their buffers.
	Poll()

	// RequestCapture asks for window's framebuffer in the first frame whose
	// acquire runs after it, the next one when a frame is drawing: gfx's flush
	// copies it after every submit order and before the present, and
	// CapturedEvent delivers it a frame later. A window already being
	// captured answers ErrCaptureBusy, and one whose surface is not yet
	// configured, or whose format is not 8-bit BGRA or RGBA,
	// ErrCaptureUnsupported.
	RequestCapture(window platform.Window) error
	// WithdrawCapture withdraws window's capture request if no frame's
	// acquire has taken it yet, so the window may be captured again at once,
	// and answers whether it did: a caller that gave up waiting leaves no
	// request in flight. A request a frame has taken is not withdrawn, and
	// CapturedEvent delivers it as any other.
	WithdrawCapture(window platform.Window) bool
}

// ElevateDeviceAccess answers the Device a job holds the write lock on as an
// ExclusiveDevice. Only the write handle gives it, so a job holding the read
// lock cannot reach the exclusive operations.
func ElevateDeviceAccess(handle kernel.Write[Device]) ExclusiveDevice {
	return exclusiveDevice{device: handle.Get().(*device)}
}

// ExclusiveDevice is the Device as one job alone holds it, for what no other
// job may overlap. ElevateDeviceAccess gives it; it is no resource.
type ExclusiveDevice interface {
	Device
	// WaitIdle returns once the GPU has finished everything submitted.
	WaitIdle() error

	// RequestSurface replaces the surface request and marks every surface to
	// be configured again, between frames, from the next frame on.
	RequestSurface(request SurfaceRequest)
}
