package recording

import (
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
)

// AdapterInfo is what the recording adapter answers for Info.
var AdapterInfo = gfx.AdapterInfo{
	Name:       "recording",
	Vendor:     "cog",
	DeviceType: gfx.DeviceTypeCPU,
	Backend:    gfx.BackendEmpty,
}

// TimestampPeriod is what the recording device answers for TimestampPeriod:
// one nanosecond a tick.
const TimestampPeriod float32 = 1

// CallKind names a kind of backend call, for AnswerNext and for the calls
// a Recording holds.
type CallKind uint16

const (
	// CallKindRequestAdapter is BackendSocket.RequestAdapter, its Arguments
	// the gfx.RequestAdapterOptions.
	CallKindRequestAdapter CallKind = iota
	// CallKindRequestDevice is BackendAdapter.RequestDevice, its Arguments
	// the gfx.DeviceDescriptor.
	CallKindRequestDevice
	// CallKindWaitIdle is BackendDevice.WaitIdle, with no Arguments.
	CallKindWaitIdle
	// CallKindReleaseDevice is BackendDevice.Release, with no Arguments.
	CallKindReleaseDevice
	// CallKindReleaseAdapter is BackendAdapter.Release, with no Arguments.
	CallKindReleaseAdapter
	// CallKindReleaseInstance is BackendSocket.Release, with no Arguments.
	CallKindReleaseInstance
	// CallKindCreateSurface is BackendSocket.CreateSurface, its Arguments a
	// CreateSurfaceArguments.
	CallKindCreateSurface
	// CallKindReleaseSurface is BackendSocket.ReleaseSurface, its Arguments
	// the platform.Window.
	CallKindReleaseSurface
	// CallKindSurfaceCapabilities is BackendDevice.SurfaceCapabilities, its
	// Arguments the platform.Window; Capabilities answered replace
	// SurfaceCapabilities.
	CallKindSurfaceCapabilities
	// CallKindConfigureSurface is BackendDevice.ConfigureSurface, its
	// Arguments a ConfigureSurfaceArguments.
	CallKindConfigureSurface
	// CallKindAcquireFramebuffer is BackendDevice.AcquireFramebuffer, its
	// Arguments an AcquireFramebufferArguments.
	CallKindAcquireFramebuffer
	// CallKindPresent is BackendDevice.Present, its Arguments the
	// platform.Window.
	CallKindPresent
	// CallKindDiscardFramebuffer is BackendDevice.DiscardFramebuffer, its
	// Arguments the platform.Window.
	CallKindDiscardFramebuffer
	// CallKindFinish is an encoder's Finish, with no Arguments; an Error
	// answered fails it.
	CallKindFinish
	// CallKindSubmit is BackendDevice.Submit, with no Arguments, its buffers
	// the Submission recorded; an Error answered fails it, and nothing is
	// submitted.
	CallKindSubmit
	// CallKindCreateBuffer is BackendDevice.CreateBuffer, its Arguments a
	// CreateBufferArguments.
	CallKindCreateBuffer
	// CallKindReleaseBuffer is BackendDevice.ReleaseBuffer, its Arguments the
	// gfx.Buffer.
	CallKindReleaseBuffer
	// CallKindCreateTexture is BackendDevice.CreateTexture, its Arguments a
	// CreateTextureArguments.
	CallKindCreateTexture
	// CallKindReleaseTexture is BackendDevice.ReleaseTexture, its Arguments
	// the gfx.Texture.
	CallKindReleaseTexture
	// CallKindCreateTextureView is BackendDevice.CreateTextureView, its
	// Arguments a CreateTextureViewArguments.
	CallKindCreateTextureView
	// CallKindReleaseTextureView is BackendDevice.ReleaseTextureView, its
	// Arguments the gfx.TextureView.
	CallKindReleaseTextureView
	// CallKindCreateSampler is BackendDevice.CreateSampler, its Arguments a
	// CreateSamplerArguments.
	CallKindCreateSampler
	// CallKindReleaseSampler is BackendDevice.ReleaseSampler, its Arguments the
	// gfx.Sampler.
	CallKindReleaseSampler
	// CallKindCreateQuerySet is BackendDevice.CreateQuerySet, its Arguments a
	// CreateQuerySetArguments; it answers gfx.ErrQuerySetsUnavailable unless
	// Instance.EnableTimestamps has enabled timestamps.
	CallKindCreateQuerySet
	// CallKindReleaseQuerySet is BackendDevice.ReleaseQuerySet, its Arguments
	// the gfx.QuerySet.
	CallKindReleaseQuerySet
	// CallKindPreprocessShader is BackendSocket.PreprocessShader, its
	// Arguments a PreprocessShaderArguments.
	CallKindPreprocessShader
	// CallKindCreateShaderModule is BackendDevice.CreateShaderModule, its
	// Arguments a CreateShaderModuleArguments.
	CallKindCreateShaderModule
	// CallKindReleaseShaderModule is BackendDevice.ReleaseShaderModule, its
	// Arguments the gfx.ShaderModule.
	CallKindReleaseShaderModule
	// CallKindCreateBindGroupLayout is BackendDevice.CreateBindGroupLayout, its
	// Arguments a CreateBindGroupLayoutArguments.
	CallKindCreateBindGroupLayout
	// CallKindReleaseBindGroupLayout is BackendDevice.ReleaseBindGroupLayout,
	// its Arguments the gfx.BindGroupLayout.
	CallKindReleaseBindGroupLayout
	// CallKindCreateBindGroup is BackendDevice.CreateBindGroup, its Arguments a
	// CreateBindGroupArguments.
	CallKindCreateBindGroup
	// CallKindReleaseBindGroup is BackendDevice.ReleaseBindGroup, its Arguments
	// the gfx.BindGroup.
	CallKindReleaseBindGroup
	// CallKindCreatePipelineLayout is BackendDevice.CreatePipelineLayout, its
	// Arguments a CreatePipelineLayoutArguments.
	CallKindCreatePipelineLayout
	// CallKindReleasePipelineLayout is BackendDevice.ReleasePipelineLayout, its
	// Arguments the gfx.PipelineLayout.
	CallKindReleasePipelineLayout
	// CallKindCreateRenderPipeline is BackendDevice.CreateRenderPipeline, its
	// Arguments a CreateRenderPipelineArguments.
	CallKindCreateRenderPipeline
	// CallKindReleaseRenderPipeline is BackendDevice.ReleaseRenderPipeline, its
	// Arguments the gfx.RenderPipeline.
	CallKindReleaseRenderPipeline
	// CallKindCreateComputePipeline is BackendDevice.CreateComputePipeline, its
	// Arguments a CreateComputePipelineArguments.
	CallKindCreateComputePipeline
	// CallKindReleaseComputePipeline is BackendDevice.ReleaseComputePipeline,
	// its Arguments the gfx.ComputePipeline.
	CallKindReleaseComputePipeline
	// CallKindReflectRenderPipelineLayout is
	// BackendDevice.ReflectRenderPipelineLayout, its Arguments the
	// gfx.RenderPipelineDescriptor.
	CallKindReflectRenderPipelineLayout
	// CallKindReflectComputePipelineLayout is
	// BackendDevice.ReflectComputePipelineLayout, its Arguments the
	// gfx.ComputePipelineDescriptor.
	CallKindReflectComputePipelineLayout
	// CallKindReflectVertexInputs is BackendDevice.ReflectVertexInputs, its
	// Arguments a ReflectVertexInputsArguments.
	CallKindReflectVertexInputs
	// CallKindReflectBindings is BackendDevice.ReflectBindings, its
	// Arguments the gfx.ShaderModule.
	CallKindReflectBindings
	// CallKindReflectEntryPoints is BackendDevice.ReflectEntryPoints, its
	// Arguments the gfx.ShaderModule.
	CallKindReflectEntryPoints
	// CallKindWriteBuffer is BackendDevice.WriteBuffer, its Arguments a
	// WriteBufferArguments.
	CallKindWriteBuffer
	// CallKindWriteTexture is BackendDevice.WriteTexture, its Arguments a
	// WriteTextureArguments.
	CallKindWriteTexture
	// CallKindMapBuffer is BackendDevice.MapBuffer, its Arguments a
	// MapBufferArguments.
	CallKindMapBuffer
	// CallKindUnmapBuffer is BackendDevice.UnmapBuffer, its Arguments the
	// gfx.Buffer.
	CallKindUnmapBuffer
	// CallKindMapStatus is BackendDevice.MapStatus, for AnswerNext only: it
	// only reads, and is never recorded. An Error answered fails the map of
	// the buffer asked about, which ends it.
	CallKindMapStatus
)

// SurfaceCapabilities is what the recording adapter answers for every
// surface's capabilities, unless AnswerNext queues others.
var SurfaceCapabilities = gfx.SurfaceCapabilities{
	Formats: []gfx.TextureFormat{
		gfx.TextureFormatBGRA8Unorm, gfx.TextureFormatBGRA8UnormSrgb,
		gfx.TextureFormatRGBA8Unorm, gfx.TextureFormatRGBA8UnormSrgb,
	},
	PresentModes: []gfx.PresentMode{
		gfx.PresentModeFifo, gfx.PresentModeFifoRelaxed,
		gfx.PresentModeImmediate, gfx.PresentModeMailbox,
	},
	AlphaModes: []gfx.CompositeAlphaMode{gfx.CompositeAlphaModeOpaque},
}

// Answer is what AnswerNext makes a call answer: Status for an acquire or a
// present, Capabilities for a surface's capabilities, zero for
// SurfaceCapabilities, BindGroupLayouts for a pipeline's reflection,
// VertexInputs for a vertex entry point's, Bindings and EntryPoints for a
// module's, each in place of what the module's WGSL reflects and none when
// nil, Error for any call.
type Answer struct {
	Status           uint8
	Capabilities     gfx.SurfaceCapabilities
	BindGroupLayouts []gfx.BindGroupLayoutDescriptor
	VertexInputs     []gfx.VertexInput
	Bindings         []gfx.ShaderBinding
	EntryPoints      []gfx.ShaderEntryPoint
	Error            error
}

// Recording is every call that reached the adapter while it recorded, as
// typed values, none after Instance.DisableRecording. The
// order of Submissions and of the surface calls is deterministic, since gfx
// sorts and chains them; the order of Calls from parallel tasks is not, so a
// test looks them up by handle.
type Recording struct {
	// Calls are the lifecycle, write, map, surface and preprocessing calls,
	// each with its handle and a deep copy of its descriptor or data.
	// MapStatus and MappedRange only read, and are not recorded.
	Calls       []Call
	Submissions []Submission
	// submittedAfter is, for each submission, how many calls were recorded
	// before it.
	submittedAfter []int
}

// Frames answers the frames gfx drew, in order: the acquires, submissions,
// presents and discards from each frame's first acquire to its last present
// or discard. A frame with no window acquired is its one submission.
func (recording *Recording) Frames() []Frame {
	frames, _ := recording.groupFrames()
	return frames
}

// FrameCalls answers the calls of each frame Frames answers, in the same
// order: those from the call that begins the frame to the one that begins
// the next, the calls before the first frame's among its.
func (recording *Recording) FrameCalls() [][]Call {
	frames, firstCalls := recording.groupFrames()
	frameCalls := make([][]Call, len(frames))
	for index, firstCall := range firstCalls {
		end := len(recording.Calls)
		if index+1 < len(firstCalls) {
			end = firstCalls[index+1]
		}
		frameCalls[index] = recording.Calls[firstCall:end]
	}
	return frameCalls
}

// groupFrames answers the frames Frames answers, and the index of the call
// each begins at, the first frame's zero.
func (recording *Recording) groupFrames() ([]Frame, []int) {
	var frames []Frame
	var firstCalls []int
	// index is the index of the call being grouped, and current answers the
	// frame being grouped, a new one, beginning at index, when begin says the
	// last is over.
	index := 0
	current := func(begin func(last *Frame) bool) *Frame {
		if count := len(frames); count == 0 || begin(&frames[count-1]) {
			frames = append(frames, Frame{})
			firstCalls = append(firstCalls, index)
		}
		return &frames[len(frames)-1]
	}
	submission := 0
	for ; index <= len(recording.Calls); index++ {
		for ; submission < len(recording.Submissions) && recording.submittedAfter[submission] == index; submission++ {
			frame := current(func(last *Frame) bool {
				return last.ended() || (len(last.Acquired) == 0 && len(last.Submissions) > 0)
			})
			frame.Submissions = append(frame.Submissions, recording.Submissions[submission])
		}
		if index == len(recording.Calls) {
			break
		}
		call := recording.Calls[index]
		switch call.Kind {
		case CallKindAcquireFramebuffer:
			frame := current(func(last *Frame) bool { return len(last.Submissions) > 0 || last.ended() })
			if frame.Acquired == nil {
				frame.Acquired = map[platform.Window]uint8{}
			}
			frame.Acquired[call.Arguments.(AcquireFramebufferArguments).Window] = call.Status
		case CallKindPresent:
			frame := current(func(*Frame) bool { return false })
			frame.Presented = append(frame.Presented, call.Arguments.(platform.Window))
		case CallKindDiscardFramebuffer:
			frame := current(func(*Frame) bool { return false })
			frame.Discarded = append(frame.Discarded, call.Arguments.(platform.Window))
		}
	}
	if len(firstCalls) > 0 {
		firstCalls[0] = 0
	}
	return frames, firstCalls
}

// Call is one recorded call outside command buffers.
type Call struct {
	Kind CallKind
	// Arguments is the call's handle and descriptor, as the gfx types.
	Arguments any
	// Status is the status an acquire answered.
	Status uint8
	Error  error
}

// CreateSurfaceArguments are what CreateSurface was called with.
type CreateSurfaceArguments struct {
	Window platform.Window
	Native platform.NativeHandle
}

// ConfigureSurfaceArguments are what ConfigureSurface was called with.
type ConfigureSurfaceArguments struct {
	Window        platform.Window
	Configuration gfx.SurfaceConfiguration
}

// AcquireFramebufferArguments are what AcquireFramebuffer was called with.
type AcquireFramebufferArguments struct {
	Window   platform.Window
	Texture  gfx.Texture
	View     gfx.TextureView
	Captured bool
}

// CreateBufferArguments are what CreateBuffer was called with.
type CreateBufferArguments struct {
	Buffer     gfx.Buffer
	Descriptor gfx.BufferDescriptor
}

// CreateTextureArguments are what CreateTexture was called with, the
// descriptor's ViewFormats copied.
type CreateTextureArguments struct {
	Texture    gfx.Texture
	Descriptor gfx.TextureDescriptor
}

// CreateTextureViewArguments are what CreateTextureView was called with.
type CreateTextureViewArguments struct {
	View       gfx.TextureView
	Texture    gfx.Texture
	Descriptor gfx.TextureViewDescriptor
}

// CreateSamplerArguments are what CreateSampler was called with.
type CreateSamplerArguments struct {
	Sampler    gfx.Sampler
	Descriptor gfx.SamplerDescriptor
}

// CreateQuerySetArguments are what CreateQuerySet was called with.
type CreateQuerySetArguments struct {
	QuerySet   gfx.QuerySet
	Descriptor gfx.QuerySetDescriptor
}

// PreprocessShaderArguments are what PreprocessShader was called with, the
// defines copied; the filesystem is left out.
type PreprocessShaderArguments struct {
	Path    string
	Defines []gfx.ShaderDefine
}

// CreateShaderModuleArguments are what CreateShaderModule was called with.
type CreateShaderModuleArguments struct {
	Module     gfx.ShaderModule
	Descriptor gfx.ShaderModuleDescriptor
}

// CreateBindGroupLayoutArguments are what CreateBindGroupLayout was called
// with.
type CreateBindGroupLayoutArguments struct {
	Layout     gfx.BindGroupLayout
	Descriptor gfx.BindGroupLayoutDescriptor
}

// CreateBindGroupArguments are what CreateBindGroup was called with.
type CreateBindGroupArguments struct {
	Group      gfx.BindGroup
	Descriptor gfx.BindGroupDescriptor
}

// CreatePipelineLayoutArguments are what CreatePipelineLayout was called
// with.
type CreatePipelineLayoutArguments struct {
	Layout     gfx.PipelineLayout
	Descriptor gfx.PipelineLayoutDescriptor
}

// CreateRenderPipelineArguments are what CreateRenderPipeline was called
// with.
type CreateRenderPipelineArguments struct {
	Pipeline   gfx.RenderPipeline
	Descriptor gfx.RenderPipelineDescriptor
}

// CreateComputePipelineArguments are what CreateComputePipeline was called
// with.
type CreateComputePipelineArguments struct {
	Pipeline   gfx.ComputePipeline
	Descriptor gfx.ComputePipelineDescriptor
}

// ReflectVertexInputsArguments are what ReflectVertexInputs was called with.
type ReflectVertexInputsArguments struct {
	Module     gfx.ShaderModule
	EntryPoint string
}

// WriteBufferArguments are what WriteBuffer was called with, the data copied.
type WriteBufferArguments struct {
	Buffer gfx.Buffer
	Offset uint64
	Data   []byte
}

// WriteTextureArguments are what WriteTexture was called with, the data
// copied.
type WriteTextureArguments struct {
	Destination gfx.ImageCopyTexture
	Data        []byte
	Layout      gfx.ImageDataLayout
	Size        gfx.Extent3D
}

// MapBufferArguments are what MapBuffer was called with.
type MapBufferArguments struct {
	Buffer gfx.Buffer
	Mode   gfx.MapMode
	Offset uint64
	Size   uint64
}

// Submission is one submit's command buffers, in the order submitted.
type Submission struct {
	Buffers []CommandBuffer
}

// CommandBuffer is one finished encoder: the label it was made with, and its
// passes, and the copies and clears recorded outside them, in order.
type CommandBuffer struct {
	Label    string
	Commands []Command
}

// Frame is one frame as the adapter saw it: each window's acquire status, the
// submissions, the presents, and the framebuffers discarded unpresented.
type Frame struct {
	Acquired    map[platform.Window]uint8
	Submissions []Submission
	Presented   []platform.Window
	Discarded   []platform.Window
}

// ended answers whether f has presented or discarded a framebuffer, so the
// calls after its last are another frame's.
func (f *Frame) ended() bool { return len(f.Presented) > 0 || len(f.Discarded) > 0 }
