package gogpu

import (
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/platform"
	host "github.com/dvoyni/gogpu"
	"github.com/dvoyni/wgpu"
	"github.com/gogpu/gputypes"
)

// adapter is gogpu's adapter, which the started HostLoop brought up with no
// device. A replacement from a fresh adapter leaves it answering the first
// one's information, features and limits.
type adapter struct {
	loop *host.HostLoop
	app  *host.App
	// windows is the plugin's map of the windows open to gogpu's.
	windows map[platform.Window]*host.Window
	adapter *wgpu.Adapter
	// deviceRequested is whether RequestDevice has requested gogpu's device,
	// so that its next request, a recovery's, replaces it.
	deviceRequested bool
}

// Info answers gogpu's adapter's information.
func (a *adapter) Info() gfx.AdapterInfo {
	info := a.adapter.Info()
	return gfx.AdapterInfo{
		Name:       info.Name,
		Vendor:     info.Vendor,
		VendorID:   info.VendorID,
		DeviceID:   info.DeviceID,
		DeviceType: gfx.DeviceType(info.DeviceType),
		Driver:     info.Driver,
		DriverInfo: info.DriverInfo,
		Backend:    gfx.Backend(info.Backend),
	}
}

// Features answers gogpu's adapter's features, whose bits are gfx's.
func (a *adapter) Features() gfx.FeatureFlags { return gfx.FeatureFlags(a.adapter.Features()) }

// Limits answers gogpu's adapter's limits.
func (a *adapter) Limits() gfx.Limits {
	limits := a.adapter.Limits()
	return gfx.Limits{
		MaxTextureDimension1D:                     limits.MaxTextureDimension1D,
		MaxTextureDimension2D:                     limits.MaxTextureDimension2D,
		MaxTextureDimension3D:                     limits.MaxTextureDimension3D,
		MaxTextureArrayLayers:                     limits.MaxTextureArrayLayers,
		MaxBindGroups:                             limits.MaxBindGroups,
		MaxBindGroupsPlusVertexBuffers:            limits.MaxBindGroupsPlusVertexBuffers,
		MaxBindingsPerBindGroup:                   limits.MaxBindingsPerBindGroup,
		MaxDynamicUniformBuffersPerPipelineLayout: limits.MaxDynamicUniformBuffersPerPipelineLayout,
		MaxDynamicStorageBuffersPerPipelineLayout: limits.MaxDynamicStorageBuffersPerPipelineLayout,
		MaxSampledTexturesPerShaderStage:          limits.MaxSampledTexturesPerShaderStage,
		MaxSamplersPerShaderStage:                 limits.MaxSamplersPerShaderStage,
		MaxStorageBuffersPerShaderStage:           limits.MaxStorageBuffersPerShaderStage,
		MaxStorageTexturesPerShaderStage:          limits.MaxStorageTexturesPerShaderStage,
		MaxUniformBuffersPerShaderStage:           limits.MaxUniformBuffersPerShaderStage,
		MaxUniformBufferBindingSize:               limits.MaxUniformBufferBindingSize,
		MaxStorageBufferBindingSize:               limits.MaxStorageBufferBindingSize,
		MinUniformBufferOffsetAlignment:           limits.MinUniformBufferOffsetAlignment,
		MinStorageBufferOffsetAlignment:           limits.MinStorageBufferOffsetAlignment,
		MaxVertexBuffers:                          limits.MaxVertexBuffers,
		MaxBufferSize:                             limits.MaxBufferSize,
		MaxVertexAttributes:                       limits.MaxVertexAttributes,
		MaxVertexBufferArrayStride:                limits.MaxVertexBufferArrayStride,
		MaxInterStageShaderVariables:              limits.MaxInterStageShaderVariables,
		MaxColorAttachments:                       limits.MaxColorAttachments,
		MaxColorAttachmentBytesPerSample:          limits.MaxColorAttachmentBytesPerSample,
		MaxComputeWorkgroupStorageSize:            limits.MaxComputeWorkgroupStorageSize,
		MaxComputeInvocationsPerWorkgroup:         limits.MaxComputeInvocationsPerWorkgroup,
		MaxComputeWorkgroupSizeX:                  limits.MaxComputeWorkgroupSizeX,
		MaxComputeWorkgroupSizeY:                  limits.MaxComputeWorkgroupSizeY,
		MaxComputeWorkgroupSizeZ:                  limits.MaxComputeWorkgroupSizeZ,
		MaxComputeWorkgroupsPerDimension:          limits.MaxComputeWorkgroupsPerDimension,
	}
}

// RequestDevice has the HostLoop request gogpu's device with descriptor's
// features and limits, and answers it. The limits gfx's Limits lacks are the
// adapter's own: they are ray tracing's, push constants' and the like, which
// gfx never uses, and Metal reports some as zero, below WebGPU's defaults. A
// feature or limit the adapter lacks answers the fork's error naming it.
// Every later request, a recovery's after a loss, has the HostLoop replace
// the device instead, keeping every window: from the same adapter or, when
// it refuses, a fresh one, with the first request's features and limits,
// which gfx asks for again. A replacement that fails leaves gogpu no device,
// and the next request tries again.
func (a *adapter) RequestDevice(descriptor gfx.DeviceDescriptor) (gfx.BackendDevice, error) {
	if a.deviceRequested {
		if err := a.loop.ReplaceDevice(); err != nil {
			return nil, err
		}
		return newDevice(a.loop, a.app, a.windows), nil
	}
	required := descriptor.RequiredLimits
	limits := a.adapter.Limits()
	limits.MaxTextureDimension1D = required.MaxTextureDimension1D
	limits.MaxTextureDimension2D = required.MaxTextureDimension2D
	limits.MaxTextureDimension3D = required.MaxTextureDimension3D
	limits.MaxTextureArrayLayers = required.MaxTextureArrayLayers
	limits.MaxBindGroups = required.MaxBindGroups
	limits.MaxBindGroupsPlusVertexBuffers = required.MaxBindGroupsPlusVertexBuffers
	limits.MaxBindingsPerBindGroup = required.MaxBindingsPerBindGroup
	limits.MaxDynamicUniformBuffersPerPipelineLayout = required.MaxDynamicUniformBuffersPerPipelineLayout
	limits.MaxDynamicStorageBuffersPerPipelineLayout = required.MaxDynamicStorageBuffersPerPipelineLayout
	limits.MaxSampledTexturesPerShaderStage = required.MaxSampledTexturesPerShaderStage
	limits.MaxSamplersPerShaderStage = required.MaxSamplersPerShaderStage
	limits.MaxStorageBuffersPerShaderStage = required.MaxStorageBuffersPerShaderStage
	limits.MaxStorageTexturesPerShaderStage = required.MaxStorageTexturesPerShaderStage
	limits.MaxUniformBuffersPerShaderStage = required.MaxUniformBuffersPerShaderStage
	limits.MaxUniformBufferBindingSize = required.MaxUniformBufferBindingSize
	limits.MaxStorageBufferBindingSize = required.MaxStorageBufferBindingSize
	limits.MinUniformBufferOffsetAlignment = required.MinUniformBufferOffsetAlignment
	limits.MinStorageBufferOffsetAlignment = required.MinStorageBufferOffsetAlignment
	limits.MaxVertexBuffers = required.MaxVertexBuffers
	limits.MaxBufferSize = required.MaxBufferSize
	limits.MaxVertexAttributes = required.MaxVertexAttributes
	limits.MaxVertexBufferArrayStride = required.MaxVertexBufferArrayStride
	limits.MaxInterStageShaderVariables = required.MaxInterStageShaderVariables
	limits.MaxColorAttachments = required.MaxColorAttachments
	limits.MaxColorAttachmentBytesPerSample = required.MaxColorAttachmentBytesPerSample
	limits.MaxComputeWorkgroupStorageSize = required.MaxComputeWorkgroupStorageSize
	limits.MaxComputeInvocationsPerWorkgroup = required.MaxComputeInvocationsPerWorkgroup
	limits.MaxComputeWorkgroupSizeX = required.MaxComputeWorkgroupSizeX
	limits.MaxComputeWorkgroupSizeY = required.MaxComputeWorkgroupSizeY
	limits.MaxComputeWorkgroupSizeZ = required.MaxComputeWorkgroupSizeZ
	limits.MaxComputeWorkgroupsPerDimension = required.MaxComputeWorkgroupsPerDimension
	if err := a.loop.RequestDevice(gputypes.Features(descriptor.RequiredFeatures), &limits); err != nil {
		return nil, err
	}
	a.deviceRequested = true
	return newDevice(a.loop, a.app, a.windows), nil
}

// Release does nothing: gogpu's adapter goes with the HostLoop, and the
// instance answers it again to a recovery's request.
func (*adapter) Release() {}
