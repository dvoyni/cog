//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpu

import (
	"structs"
	"unsafe"
)

// What the binding calls of wgpu.h, wgpu-native's own header, written by hand
// from v29.0.1.1's headers/wgpu.h: the instance's extras that choose its
// backends, the surface configuration's frame latency, the native features
// and the Occluded status, submitting for an index and polling, the timestamp
// period, the multi-draw calls, the passes' timestamps, clearing a texture,
// the log, and the version.

// The structure types wgpu.h adds, WGPUNativeSType's values.
const (
	STypeDeviceExtras                SType = 0x00030001
	STypeNativeLimits                SType = 0x00030002
	STypeShaderSourceGLSL            SType = 0x00030003
	STypeInstanceExtras              SType = 0x00030004
	STypeBindGroupEntryExtras        SType = 0x00030005
	STypeBindGroupLayoutEntryExtras  SType = 0x00030006
	STypeQuerySetDescriptorExtras    SType = 0x00030007
	STypeSurfaceConfigurationExtras  SType = 0x00030008
	STypeSurfaceSourceSwapChainPanel SType = 0x00030009
	STypePrimitiveStateExtras        SType = 0x0003000A
	STypeSamplerDescriptorExtras     SType = 0x0003000B
)

// SurfaceGetCurrentTextureStatusOccluded is what wgpuSurfaceGetCurrentTexture
// answers on Metal while the window is wholly covered, wgpu.h's
// WGPUSurfaceGetCurrentTextureStatus_Occluded.
const SurfaceGetCurrentTextureStatusOccluded SurfaceGetCurrentTextureStatus = 0x00030001

// The features wgpu.h adds, WGPUNativeFeature's values, which a FeatureName
// list holds beside webgpu.h's.
const (
	NativeFeatureImmediates                                            FeatureName = 0x00030001
	NativeFeatureTextureAdapterSpecificFormatFeatures                  FeatureName = 0x00030002
	NativeFeatureMultiDrawIndirectCount                                FeatureName = 0x00030004
	NativeFeatureVertexWritableStorage                                 FeatureName = 0x00030005
	NativeFeatureTextureBindingArray                                   FeatureName = 0x00030006
	NativeFeatureSampledTextureAndStorageBufferArrayNonUniformIndexing FeatureName = 0x00030007
	NativeFeaturePipelineStatisticsQuery                               FeatureName = 0x00030008
	NativeFeatureStorageResourceBindingArray                           FeatureName = 0x00030009
	NativeFeaturePartiallyBoundBindingArray                            FeatureName = 0x0003000A
	NativeFeatureTextureFormat16bitNorm                                FeatureName = 0x0003000B
	NativeFeatureTextureCompressionAstcHdr                             FeatureName = 0x0003000C
	NativeFeatureMappablePrimaryBuffers                                FeatureName = 0x0003000E
	NativeFeatureBufferBindingArray                                    FeatureName = 0x0003000F
	NativeFeatureStorageTextureArrayNonUniformIndexing                 FeatureName = 0x00030010
	NativeFeatureAddressModeClampToZero                                FeatureName = 0x00030011
	NativeFeatureAddressModeClampToBorder                              FeatureName = 0x00030012
	NativeFeaturePolygonModeLine                                       FeatureName = 0x00030013
	NativeFeaturePolygonModePoint                                      FeatureName = 0x00030014
	NativeFeatureConservativeRasterization                             FeatureName = 0x00030015
	NativeFeatureClearTexture                                          FeatureName = 0x00030016
	NativeFeatureMultiview                                             FeatureName = 0x00030018
	NativeFeatureVertexAttribute64bit                                  FeatureName = 0x00030019
	NativeFeatureTextureFormatNv12                                     FeatureName = 0x0003001A
	NativeFeatureRayQuery                                              FeatureName = 0x0003001C
	NativeFeatureShaderF64                                             FeatureName = 0x0003001D
	NativeFeatureShaderI16                                             FeatureName = 0x0003001E
	NativeFeatureShaderEarlyDepthTest                                  FeatureName = 0x00030020
	NativeFeatureSubgroup                                              FeatureName = 0x00030021
	NativeFeatureSubgroupVertex                                        FeatureName = 0x00030022
	NativeFeatureSubgroupBarrier                                       FeatureName = 0x00030023
	NativeFeatureTimestampQueryInsideEncoders                          FeatureName = 0x00030024
	NativeFeatureTimestampQueryInsidePasses                            FeatureName = 0x00030025
	NativeFeatureShaderInt64                                           FeatureName = 0x00030026
	NativeFeatureShaderFloat32Atomic                                   FeatureName = 0x00030027
	NativeFeatureTextureAtomic                                         FeatureName = 0x00030028
	NativeFeatureTextureFormatP010                                     FeatureName = 0x00030029
	NativeFeaturePipelineCache                                         FeatureName = 0x0003002B
	NativeFeatureShaderInt64AtomicMinMax                               FeatureName = 0x0003002C
	NativeFeatureShaderInt64AtomicAllOps                               FeatureName = 0x0003002D
	NativeFeatureTextureInt64Atomic                                    FeatureName = 0x00030030
	NativeFeatureShaderBarycentrics                                    FeatureName = 0x00030037
	NativeFeatureSelectiveMultiview                                    FeatureName = 0x00030038
	NativeFeatureMultisampleArray                                      FeatureName = 0x0003003A
	NativeFeatureCooperativeMatrix                                     FeatureName = 0x0003003B
	NativeFeatureShaderPerVertex                                       FeatureName = 0x0003003C
	NativeFeatureShaderDrawIndex                                       FeatureName = 0x0003003D
	NativeFeatureAccelerationStructureBindingArray                     FeatureName = 0x0003003E
	NativeFeatureMemoryDecorationCoherent                              FeatureName = 0x0003003F
	NativeFeatureMemoryDecorationVolatile                              FeatureName = 0x00030040
)

// LogLevel is WGPULogLevel.
type LogLevel uint32

const (
	LogLevelOff   LogLevel = 0x00000000
	LogLevelError LogLevel = 0x00000001
	LogLevelWarn  LogLevel = 0x00000002
	LogLevelInfo  LogLevel = 0x00000003
	LogLevelDebug LogLevel = 0x00000004
	LogLevelTrace LogLevel = 0x00000005
)

// InstanceBackend is WGPUInstanceBackend, the set of backends an instance
// offers adapters on; none is all.
type InstanceBackend uint64

const (
	InstanceBackendAll           InstanceBackend = 0
	InstanceBackendVulkan        InstanceBackend = 1 << 0
	InstanceBackendGL            InstanceBackend = 1 << 1
	InstanceBackendMetal         InstanceBackend = 1 << 2
	InstanceBackendDX12          InstanceBackend = 1 << 3
	InstanceBackendBrowserWebGPU InstanceBackend = 1 << 5
	InstanceBackendPrimary       InstanceBackend = 1<<0 | 1<<2 | 1<<3 | 1<<5
	InstanceBackendSecondary     InstanceBackend = 1 << 1
)

// InstanceFlag is WGPUInstanceFlag.
type InstanceFlag uint64

const (
	InstanceFlagEmpty                              InstanceFlag = 0
	InstanceFlagDebug                              InstanceFlag = 1 << 0
	InstanceFlagValidation                         InstanceFlag = 1 << 1
	InstanceFlagDiscardHalLabels                   InstanceFlag = 1 << 2
	InstanceFlagAllowUnderlyingNoncompliantAdapter InstanceFlag = 1 << 3
	InstanceFlagGPUBasedValidation                 InstanceFlag = 1 << 4
	InstanceFlagValidationIndirectCall             InstanceFlag = 1 << 5
	InstanceFlagAutomaticTimestampNormalization    InstanceFlag = 1 << 6
	InstanceFlagDefault                            InstanceFlag = 1 << 24
	InstanceFlagDebugging                          InstanceFlag = 1 << 25
	InstanceFlagAdvancedDebugging                  InstanceFlag = 1 << 26
	InstanceFlagWithEnv                            InstanceFlag = 1 << 27
)

// Dx12Compiler is WGPUDx12Compiler.
type Dx12Compiler uint32

const (
	Dx12CompilerUndefined Dx12Compiler = 0x00000000
	Dx12CompilerFxc       Dx12Compiler = 0x00000001
	Dx12CompilerDxc       Dx12Compiler = 0x00000002
)

// Gles3MinorVersion is WGPUGles3MinorVersion.
type Gles3MinorVersion uint32

const (
	Gles3MinorVersionAutomatic Gles3MinorVersion = 0x00000000
	Gles3MinorVersionVersion0  Gles3MinorVersion = 0x00000001
	Gles3MinorVersionVersion1  Gles3MinorVersion = 0x00000002
	Gles3MinorVersionVersion2  Gles3MinorVersion = 0x00000003
)

// GLFenceBehaviour is WGPUGLFenceBehaviour.
type GLFenceBehaviour uint32

const (
	GLFenceBehaviourNormal     GLFenceBehaviour = 0x00000000
	GLFenceBehaviourAutoFinish GLFenceBehaviour = 0x00000001
)

// DxcMaxShaderModel is WGPUDxcMaxShaderModel.
type DxcMaxShaderModel uint32

const (
	DxcMaxShaderModelV6_0 DxcMaxShaderModel = 0x00000000
	DxcMaxShaderModelV6_1 DxcMaxShaderModel = 0x00000001
	DxcMaxShaderModelV6_2 DxcMaxShaderModel = 0x00000002
	DxcMaxShaderModelV6_3 DxcMaxShaderModel = 0x00000003
	DxcMaxShaderModelV6_4 DxcMaxShaderModel = 0x00000004
	DxcMaxShaderModelV6_5 DxcMaxShaderModel = 0x00000005
	DxcMaxShaderModelV6_6 DxcMaxShaderModel = 0x00000006
	DxcMaxShaderModelV6_7 DxcMaxShaderModel = 0x00000007
)

// Dx12SwapchainKind is WGPUDx12SwapchainKind.
type Dx12SwapchainKind uint32

const (
	Dx12SwapchainKindUndefined      Dx12SwapchainKind = 0x00000000
	Dx12SwapchainKindDxgiFromHwnd   Dx12SwapchainKind = 0x00000001
	Dx12SwapchainKindDxgiFromVisual Dx12SwapchainKind = 0x00000002
)

// NativeDisplayHandleType is WGPUNativeDisplayHandleType.
type NativeDisplayHandleType uint32

const (
	NativeDisplayHandleTypeNone    NativeDisplayHandleType = 0x00000000
	NativeDisplayHandleTypeXlib    NativeDisplayHandleType = 0x00000001
	NativeDisplayHandleTypeXcb     NativeDisplayHandleType = 0x00000002
	NativeDisplayHandleTypeWayland NativeDisplayHandleType = 0x00000003
)

// NativeDisplayHandle is WGPUNativeDisplayHandle, which only the GL backend
// on Wayland needs. Its data is a union of WGPUXlibDisplayHandle,
// WGPUXcbDisplayHandle and WGPUWaylandDisplayHandle, each a pointer then, for
// the first two, a screen: Data holds any of them.
type NativeDisplayHandle struct {
	_    structs.HostLayout
	Type NativeDisplayHandleType
	Data NativeDisplayHandleData
}

// NativeDisplayHandleData is the union of NativeDisplayHandle: the display
// or connection, an address from C that Go never follows, and the screen for
// Xlib and XCB.
type NativeDisplayHandleData struct {
	_       structs.HostLayout
	Display uintptr
	Screen  int32
}

// InstanceExtras is WGPUInstanceExtras, chained to an InstanceDescriptor to
// choose the instance's backends and flags.
type InstanceExtras struct {
	_                       structs.HostLayout
	Chain                   ChainedStruct
	Backends                InstanceBackend
	Flags                   InstanceFlag
	Dx12ShaderCompiler      Dx12Compiler
	Gles3MinorVersion       Gles3MinorVersion
	GLFenceBehaviour        GLFenceBehaviour
	DxcPath                 StringView
	DxcMaxShaderModel       DxcMaxShaderModel
	Dx12PresentationSystem  Dx12SwapchainKind
	BudgetForDeviceCreation *uint8
	BudgetForDeviceLoss     *uint8
	DisplayHandle           NativeDisplayHandle
}

// SurfaceConfigurationExtras is WGPUSurfaceConfigurationExtras, chained to a
// SurfaceConfiguration to set how many frames may queue.
type SurfaceConfigurationExtras struct {
	_                          structs.HostLayout
	Chain                      ChainedStruct
	DesiredMaximumFrameLatency uint32
}

// ImageSubresourceRange is WGPUImageSubresourceRange, the part of a texture
// CommandEncoderClearTexture clears.
type ImageSubresourceRange struct {
	_               structs.HostLayout
	Aspect          TextureAspect
	BaseMipLevel    uint32
	MipLevelCount   uint32
	BaseArrayLayer  uint32
	ArrayLayerCount uint32
}

// SubmissionIndex is WGPUSubmissionIndex, a submit's index on its device,
// counted from one.
type SubmissionIndex uint64

// LogCallback is WGPULogCallback as Go receives it from the trampoline
// NewLogCallback makes.
type LogCallback func(level LogLevel, message StringView, userdata uintptr)

// nativeProcs holds the address of every function of wgpu.h the binding
// calls, which Load resolves, and the Go function purego.RegisterFunc makes
// of the one that answers a float.
var nativeProcs struct {
	commandEncoderClearTexture                     uintptr
	computePassEncoderWriteTimestamp               uintptr
	devicePoll                                     uintptr
	queueGetTimestampPeriod                        func(Queue) float32
	queueSubmitForIndex                            uintptr
	renderPassEncoderMultiDrawIndexedIndirect      uintptr
	renderPassEncoderMultiDrawIndexedIndirectCount uintptr
	renderPassEncoderMultiDrawIndirect             uintptr
	renderPassEncoderMultiDrawIndirectCount        uintptr
	renderPassEncoderWriteTimestamp                uintptr
	setLogCallback                                 uintptr
	setLogLevel                                    uintptr
}

// nativeProcSymbols names each function of nativeProcs as wgpu-native
// exports it. wgpuGetVersion is not among them: Load calls it first, alone.
var nativeProcSymbols = []procSymbol{
	{name: "wgpuCommandEncoderClearTexture", address: &nativeProcs.commandEncoderClearTexture},
	{name: "wgpuComputePassEncoderWriteTimestamp", address: &nativeProcs.computePassEncoderWriteTimestamp},
	{name: "wgpuDevicePoll", address: &nativeProcs.devicePoll},
	{name: "wgpuQueueGetTimestampPeriod", function: &nativeProcs.queueGetTimestampPeriod},
	{name: "wgpuQueueSubmitForIndex", address: &nativeProcs.queueSubmitForIndex},
	{name: "wgpuRenderPassEncoderMultiDrawIndexedIndirect", address: &nativeProcs.renderPassEncoderMultiDrawIndexedIndirect},
	{name: "wgpuRenderPassEncoderMultiDrawIndexedIndirectCount", address: &nativeProcs.renderPassEncoderMultiDrawIndexedIndirectCount},
	{name: "wgpuRenderPassEncoderMultiDrawIndirect", address: &nativeProcs.renderPassEncoderMultiDrawIndirect},
	{name: "wgpuRenderPassEncoderMultiDrawIndirectCount", address: &nativeProcs.renderPassEncoderMultiDrawIndirectCount},
	{name: "wgpuRenderPassEncoderWriteTimestamp", address: &nativeProcs.renderPassEncoderWriteTimestamp},
	{name: "wgpuSetLogCallback", address: &nativeProcs.setLogCallback},
	{name: "wgpuSetLogLevel", address: &nativeProcs.setLogLevel},
}

// QueueSubmitForIndex calls wgpuQueueSubmitForIndex: it submits commands, as
// QueueSubmit does, and answers the submit's index.
func (c *Caller) QueueSubmitForIndex(queue Queue, commands []CommandBuffer) SubmissionIndex {
	c.word(uintptr(queue))
	c.word(uintptr(len(commands)))
	c.word(uintptr(unsafe.Pointer(unsafe.SliceData(commands))))
	return SubmissionIndex(c.call(nativeProcs.queueSubmitForIndex))
}

// QueueGetTimestampPeriod calls wgpuQueueGetTimestampPeriod: the nanoseconds
// a timestamp query's tick lasts.
func (c *Caller) QueueGetTimestampPeriod(queue Queue) float32 {
	return nativeProcs.queueGetTimestampPeriod(queue)
}

// DevicePoll calls wgpuDevicePoll: it runs the callbacks of the work that has
// finished, after waiting for submissionIndex, or for all submitted work when
// it is nil, if wait is set. It answers whether the queue is empty.
func (c *Caller) DevicePoll(device Device, wait bool, submissionIndex *SubmissionIndex) bool {
	c.word(uintptr(device))
	c.word(boolWord(wait))
	c.word(uintptr(unsafe.Pointer(submissionIndex)))
	return uint32(c.call(nativeProcs.devicePoll)) != 0
}

// SetLogCallback calls wgpuSetLogCallback: wgpu-native's log goes to
// callback, a C function NewLogCallback answered, with userdata.
func (c *Caller) SetLogCallback(callback uintptr, userdata uintptr) {
	c.word(callback)
	c.word(userdata)
	c.call(nativeProcs.setLogCallback)
}

// SetLogLevel calls wgpuSetLogLevel: the least severe message logged.
func (c *Caller) SetLogLevel(level LogLevel) {
	c.word(uintptr(level))
	c.call(nativeProcs.setLogLevel)
}

// RenderPassEncoderMultiDrawIndirect calls
// wgpuRenderPassEncoderMultiDrawIndirect: count indirect draws from buffer
// at offset.
func (c *Caller) RenderPassEncoderMultiDrawIndirect(encoder RenderPassEncoder, buffer Buffer, offset uint64, count uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(buffer))
	c.word(uintptr(offset))
	c.word(uintptr(count))
	c.call(nativeProcs.renderPassEncoderMultiDrawIndirect)
}

// RenderPassEncoderMultiDrawIndexedIndirect calls
// wgpuRenderPassEncoderMultiDrawIndexedIndirect: count indexed indirect draws
// from buffer at offset.
func (c *Caller) RenderPassEncoderMultiDrawIndexedIndirect(encoder RenderPassEncoder, buffer Buffer, offset uint64, count uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(buffer))
	c.word(uintptr(offset))
	c.word(uintptr(count))
	c.call(nativeProcs.renderPassEncoderMultiDrawIndexedIndirect)
}

// RenderPassEncoderMultiDrawIndirectCount calls
// wgpuRenderPassEncoderMultiDrawIndirectCount: as many indirect draws from
// buffer at offset as countBuffer holds at countBufferOffset, at most
// maxCount.
func (c *Caller) RenderPassEncoderMultiDrawIndirectCount(encoder RenderPassEncoder, buffer Buffer, offset uint64, countBuffer Buffer, countBufferOffset uint64, maxCount uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(buffer))
	c.word(uintptr(offset))
	c.word(uintptr(countBuffer))
	c.word(uintptr(countBufferOffset))
	c.word(uintptr(maxCount))
	c.call(nativeProcs.renderPassEncoderMultiDrawIndirectCount)
}

// RenderPassEncoderMultiDrawIndexedIndirectCount calls
// wgpuRenderPassEncoderMultiDrawIndexedIndirectCount: as many indexed
// indirect draws from buffer at offset as countBuffer holds at
// countBufferOffset, at most maxCount.
func (c *Caller) RenderPassEncoderMultiDrawIndexedIndirectCount(encoder RenderPassEncoder, buffer Buffer, offset uint64, countBuffer Buffer, countBufferOffset uint64, maxCount uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(buffer))
	c.word(uintptr(offset))
	c.word(uintptr(countBuffer))
	c.word(uintptr(countBufferOffset))
	c.word(uintptr(maxCount))
	c.call(nativeProcs.renderPassEncoderMultiDrawIndexedIndirectCount)
}

// ComputePassEncoderWriteTimestamp calls
// wgpuComputePassEncoderWriteTimestamp: the time is written to querySet at
// queryIndex.
func (c *Caller) ComputePassEncoderWriteTimestamp(encoder ComputePassEncoder, querySet QuerySet, queryIndex uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(querySet))
	c.word(uintptr(queryIndex))
	c.call(nativeProcs.computePassEncoderWriteTimestamp)
}

// RenderPassEncoderWriteTimestamp calls wgpuRenderPassEncoderWriteTimestamp:
// the time is written to querySet at queryIndex.
func (c *Caller) RenderPassEncoderWriteTimestamp(encoder RenderPassEncoder, querySet QuerySet, queryIndex uint32) {
	c.word(uintptr(encoder))
	c.word(uintptr(querySet))
	c.word(uintptr(queryIndex))
	c.call(nativeProcs.renderPassEncoderWriteTimestamp)
}

// CommandEncoderClearTexture calls wgpuCommandEncoderClearTexture: the part
// of texture subresourceRange names is cleared to zero.
func (c *Caller) CommandEncoderClearTexture(encoder CommandEncoder, texture Texture, subresourceRange *ImageSubresourceRange) {
	c.word(uintptr(encoder))
	c.word(uintptr(texture))
	c.word(uintptr(unsafe.Pointer(subresourceRange)))
	c.call(nativeProcs.commandEncoderClearTexture)
}
