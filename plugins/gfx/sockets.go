package gfx

import (
	"io/fs"

	"github.com/dvoyni/cog/plugins/platform"
)

// BackendSocket is the backend seam, wgpu's instance mirrored: exactly one
// plugin fills it in its Init with
// configurator.BindSocket(kernel.Fill[gfx.BackendSocket](...)), wgpunative or
// the headless recording adapter, and a kernel with none panics in Spawn; a
// plugin listed after it may wrap it with a binding of its own. gfx calls it from Start on, from whichever worker
// runs the job: it pins nothing, and a backend whose platform wants the
// surface calls, or the device's replacement, on the main thread pins the
// tasks in Tasks.
//
// The backend keeps its native objects by gfx's handles: gfx allocates each
// handle, checks its generation and keeps its descriptor, and hands the
// backend the handle to store its object at Index. Descriptors and recording
// calls reach the backend as gfx's own, handles included, so nothing is
// translated.
type BackendSocket interface {
	// RequestAdapter answers the adapter options select.
	RequestAdapter(options RequestAdapterOptions) (BackendAdapter, error)
	// CreateSurface creates window's surface from its native handle, from a
	// job holding the write lock.
	CreateSurface(window platform.Window, native platform.NativeHandle) error
	// ReleaseSurface releases window's surface, from a job holding the write
	// lock, dropping a framebuffer acquired and not presented, which gfx
	// leaves for a window closed after its acquire.
	ReleaseSurface(window platform.Window)
	// PreprocessShader answers the final WGSL of the shader at path in
	// files, after the directives the backend handles, defined with defines.
	// A shader the backend refuses answers an ErrShaderSource.
	PreprocessShader(files fs.FS, path string, defines []ShaderDefine) (string, error)
	// Release releases the instance, in gfx's Destroy.
	Release()
}

// BackendAdapter is one GPU as the backend found it.
type BackendAdapter interface {
	Info() AdapterInfo
	Features() FeatureFlags
	Limits() Limits
	// RequestDevice answers the device descriptor asks for.
	RequestDevice(descriptor DeviceDescriptor) (BackendDevice, error)
	Release()
}

// BackendDevice is the backend's device and queue. Its methods are Device's,
// given the handle gfx allocated; gfx has checked every handle in a call
// before making it. Any call answering an error answers ErrDeviceLost, as
// such, for a device loss, mapped from the backend's own errors: Vulkan's
// device-lost result, DX12's removed or reset device.
//
// A backend's own validation errors are logged through LogErr, not
// answered; a call answers only what gfx and naga check in Go, and
// ErrDeviceLost.
type BackendDevice interface {
	// CreateBuffer: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateBuffer(buffer Buffer, descriptor BufferDescriptor) error
	ReleaseBuffer(buffer Buffer)
	// CreateTexture: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateTexture(texture Texture, descriptor TextureDescriptor) error
	ReleaseTexture(texture Texture)
	// CreateTextureView: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateTextureView(view TextureView, texture Texture, descriptor TextureViewDescriptor) error
	ReleaseTextureView(view TextureView)
	// CreateSampler: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateSampler(sampler Sampler, descriptor SamplerDescriptor) error
	ReleaseSampler(sampler Sampler)
	// CreateQuerySet: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateQuerySet(querySet QuerySet, descriptor QuerySetDescriptor) error
	ReleaseQuerySet(querySet QuerySet)
	TimestampPeriod() float32
	// CreateShaderModule parses the module's WGSL and reflects it once,
	// keeping the result at the module's index for the reflections of the
	// pipelines made from it; invalid WGSL answers an error. Validation
	// errors are logged, not answered, as BackendDevice says.
	CreateShaderModule(module ShaderModule, descriptor ShaderModuleDescriptor) error
	ReleaseShaderModule(module ShaderModule)
	// CreateBindGroupLayout: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateBindGroupLayout(layout BindGroupLayout, descriptor BindGroupLayoutDescriptor) error
	ReleaseBindGroupLayout(layout BindGroupLayout)
	// CreateBindGroup: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateBindGroup(group BindGroup, descriptor BindGroupDescriptor) error
	ReleaseBindGroup(group BindGroup)
	// CreatePipelineLayout: validation errors are logged, not answered, as
	// BackendDevice says.
	CreatePipelineLayout(layout PipelineLayout, descriptor PipelineLayoutDescriptor) error
	ReleasePipelineLayout(layout PipelineLayout)
	// ReflectRenderPipelineLayout answers the bind-group layouts WebGPU's
	// "auto" builds for descriptor, whose Layout is zero, from what its
	// modules' reflections keep: one for each group from 0 to the last its
	// entry points use, a group they skip answered empty, each binding
	// visible to the stages that use it. gfx creates them, and a pipeline
	// layout of them, before CreateRenderPipeline.
	ReflectRenderPipelineLayout(descriptor RenderPipelineDescriptor) ([]BindGroupLayoutDescriptor, error)
	// ReflectComputePipelineLayout is ReflectRenderPipelineLayout for a
	// compute pipeline.
	ReflectComputePipelineLayout(descriptor ComputePipelineDescriptor) ([]BindGroupLayoutDescriptor, error)
	// ReflectVertexInputs answers the inputs entryPoint of module reads at a
	// location, builtins aside, from what the module's reflection keeps; an
	// empty entryPoint is the module's one vertex entry point. gfx checks a
	// render pipeline's vertex buffers against them before
	// CreateRenderPipeline.
	ReflectVertexInputs(module ShaderModule, entryPoint string) ([]VertexInput, error)
	// ReflectBindings answers every binding module declares, those no entry
	// point uses included, in the order it declares them, from what the
	// module's reflection keeps: each with its name, and the entry points
	// that use it, through their callees too. The slices answered are the
	// caller's, shared with nothing the backend keeps. gfx answers them from
	// Device.ShaderModuleBindings.
	ReflectBindings(module ShaderModule) ([]ShaderBinding, error)
	// ReflectEntryPoints answers every entry point module declares, in the
	// order it declares them, each with its name and stage, from what the
	// module's reflection keeps. gfx answers them from
	// Device.ShaderModuleEntryPoints.
	ReflectEntryPoints(module ShaderModule) ([]ShaderEntryPoint, error)
	// CreateRenderPipeline gets an explicit layout: for an "auto" one, gfx
	// creates what ReflectRenderPipelineLayout answered before calling it.
	// Validation errors are logged, not answered, as BackendDevice says.
	CreateRenderPipeline(pipeline RenderPipeline, descriptor RenderPipelineDescriptor) error
	ReleaseRenderPipeline(pipeline RenderPipeline)
	// CreateComputePipeline: validation errors are logged, not answered, as
	// BackendDevice says.
	CreateComputePipeline(pipeline ComputePipeline, descriptor ComputePipelineDescriptor) error
	ReleaseComputePipeline(pipeline ComputePipeline)

	WriteBuffer(buffer Buffer, offset uint64, data []byte) error
	WriteTexture(destination ImageCopyTexture, data []byte, layout ImageDataLayout, size Extent3D) error

	// MapBuffer starts an asynchronous map; MapStatus answers whether it has
	// resolved, ready false while it waits on the GPU, or the error that
	// failed it, which ends it.
	MapBuffer(buffer Buffer, mode MapMode, offset, size uint64) error
	MapStatus(buffer Buffer) (ready bool, err error)
	MappedRange(buffer Buffer, offset, size uint64) ([]byte, error)
	UnmapBuffer(buffer Buffer) error
	// Poll resolves finished maps without waiting, and answers the newest
	// submission index the GPU has finished, every one at or before it
	// finished too; zero when none has.
	Poll() (completedIndex uint64)

	// CreateCommandEncoder answers an encoder; gfx wraps it to check the
	// handles recorded, and finishes it itself for a frame encoder.
	// Validation errors are logged, not answered, as BackendDevice says.
	CreateCommandEncoder(descriptor CommandEncoderDescriptor) (StandaloneCommandEncoder, error)
	// Submit answers the submission's index, counting from one on each
	// device, for Poll to say when it has finished.
	Submit(buffers ...CommandBuffer) (index uint64, err error)

	// SurfaceCapabilities answers what window's surface can be configured
	// with.
	SurfaceCapabilities(window platform.Window) SurfaceCapabilities
	// ConfigureSurface configures window's surface, opaque, from a job
	// holding the write lock, between a present and the next acquire.
	ConfigureSurface(window platform.Window, configuration SurfaceConfiguration) error

	// AcquireFramebuffer acquires window's next framebuffer and, when status
	// is Acquired or Suboptimal, stores its texture at texture's index and
	// its view at view's, until the present. When captured, gfx copies the
	// frame out of the texture, so it is a copy source: a backend whose
	// surface textures cannot be stores an offscreen texture of the
	// surface's format, and draws it onto the surface at the present.
	AcquireFramebuffer(window platform.Window, texture Texture, view TextureView, captured bool) (status AcquireStatus, err error)
	// Present presents window's acquired framebuffer, which is the
	// backend's no more whatever it answers: Presented, or Outdated or Lost
	// when its surface no longer matches the window or is gone, an error for
	// any other failure.
	Present(window platform.Window) (status PresentStatus, err error)
	// DiscardFramebuffer drops window's acquired framebuffer unpresented, so
	// it is the backend's no more, and the window's next acquire takes a new
	// one: gfx's present calls it in place of Present for a window closed or
	// hidden since the acquire, and configures a hidden one's surface again
	// before its next acquire.
	DiscardFramebuffer(window platform.Window)

	WaitIdle() error
	// Release releases the device with every object it still holds, since
	// gfx releases none on a lost device, and leaves each surface
	// unconfigured, dropping a framebuffer acquired and not presented, since
	// a lost device's frame skips its present: in gfx's Destroy, and in a
	// recovery, before the adapter is asked for a new one, which gfx fills
	// again with every object under its old handle and configures the
	// surfaces with.
	Release()
}
