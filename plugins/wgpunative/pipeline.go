//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"math"

	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative/internal/wgpu"
)

// vertexFormats are wgpu-native's vertex formats by gfx's, which webgpu.h
// numbers among its single-component and BGRA ones.
var vertexFormats = map[gfx.VertexFormat]wgpu.VertexFormat{
	gfx.VertexFormatUint8x2:      wgpu.VertexFormatUint8x2,
	gfx.VertexFormatUint8x4:      wgpu.VertexFormatUint8x4,
	gfx.VertexFormatSint8x2:      wgpu.VertexFormatSint8x2,
	gfx.VertexFormatSint8x4:      wgpu.VertexFormatSint8x4,
	gfx.VertexFormatUnorm8x2:     wgpu.VertexFormatUnorm8x2,
	gfx.VertexFormatUnorm8x4:     wgpu.VertexFormatUnorm8x4,
	gfx.VertexFormatSnorm8x2:     wgpu.VertexFormatSnorm8x2,
	gfx.VertexFormatSnorm8x4:     wgpu.VertexFormatSnorm8x4,
	gfx.VertexFormatUint16x2:     wgpu.VertexFormatUint16x2,
	gfx.VertexFormatUint16x4:     wgpu.VertexFormatUint16x4,
	gfx.VertexFormatSint16x2:     wgpu.VertexFormatSint16x2,
	gfx.VertexFormatSint16x4:     wgpu.VertexFormatSint16x4,
	gfx.VertexFormatUnorm16x2:    wgpu.VertexFormatUnorm16x2,
	gfx.VertexFormatUnorm16x4:    wgpu.VertexFormatUnorm16x4,
	gfx.VertexFormatSnorm16x2:    wgpu.VertexFormatSnorm16x2,
	gfx.VertexFormatSnorm16x4:    wgpu.VertexFormatSnorm16x4,
	gfx.VertexFormatFloat16x2:    wgpu.VertexFormatFloat16x2,
	gfx.VertexFormatFloat16x4:    wgpu.VertexFormatFloat16x4,
	gfx.VertexFormatFloat32:      wgpu.VertexFormatFloat32,
	gfx.VertexFormatFloat32x2:    wgpu.VertexFormatFloat32x2,
	gfx.VertexFormatFloat32x3:    wgpu.VertexFormatFloat32x3,
	gfx.VertexFormatFloat32x4:    wgpu.VertexFormatFloat32x4,
	gfx.VertexFormatUint32:       wgpu.VertexFormatUint32,
	gfx.VertexFormatUint32x2:     wgpu.VertexFormatUint32x2,
	gfx.VertexFormatUint32x3:     wgpu.VertexFormatUint32x3,
	gfx.VertexFormatUint32x4:     wgpu.VertexFormatUint32x4,
	gfx.VertexFormatSint32:       wgpu.VertexFormatSint32,
	gfx.VertexFormatSint32x2:     wgpu.VertexFormatSint32x2,
	gfx.VertexFormatSint32x3:     wgpu.VertexFormatSint32x3,
	gfx.VertexFormatSint32x4:     wgpu.VertexFormatSint32x4,
	gfx.VertexFormatUnorm1010102: wgpu.VertexFormatUnorm10_10_10_2,
}

// vertexStepModes are wgpu-native's step modes by gfx's: every buffer but an
// instance one steps per vertex, as in the gogpu plugin, since webgpu.h has
// no unused buffer and wgpu-native aborts on one of no attributes and no
// step mode.
var vertexStepModes = map[gfx.VertexStepMode]wgpu.VertexStepMode{
	gfx.VertexStepModeUndefined:           wgpu.VertexStepModeVertex,
	gfx.VertexStepModeVertexBufferNotUsed: wgpu.VertexStepModeVertex,
	gfx.VertexStepModeVertex:              wgpu.VertexStepModeVertex,
	gfx.VertexStepModeInstance:            wgpu.VertexStepModeInstance,
}

// primitiveTopologies, frontFaces and cullModes are wgpu-native's by gfx's,
// whose zero is the spec default where webgpu.h's is Undefined.
var (
	primitiveTopologies = map[gfx.PrimitiveTopology]wgpu.PrimitiveTopology{
		gfx.PrimitiveTopologyTriangleList:  wgpu.PrimitiveTopologyTriangleList,
		gfx.PrimitiveTopologyPointList:     wgpu.PrimitiveTopologyPointList,
		gfx.PrimitiveTopologyLineList:      wgpu.PrimitiveTopologyLineList,
		gfx.PrimitiveTopologyLineStrip:     wgpu.PrimitiveTopologyLineStrip,
		gfx.PrimitiveTopologyTriangleStrip: wgpu.PrimitiveTopologyTriangleStrip,
	}
	frontFaces = map[gfx.FrontFace]wgpu.FrontFace{
		gfx.FrontFaceCCW: wgpu.FrontFaceCCW,
		gfx.FrontFaceCW:  wgpu.FrontFaceCW,
	}
	cullModes = map[gfx.CullMode]wgpu.CullMode{
		gfx.CullModeNone:  wgpu.CullModeNone,
		gfx.CullModeFront: wgpu.CullModeFront,
		gfx.CullModeBack:  wgpu.CullModeBack,
	}
)

// CreateRenderPipeline creates wgpu-native's pipeline over the layout and
// modules stored at the descriptor's indexes, and stores it at pipeline's
// index. An empty entry point is its module's one of its stage, named to
// wgpu-native as reflected. A zero DepthStencil format, fragment module,
// strip index format or blend is none, a zero sample count one and a zero
// sample mask every sample; wgpu-native takes the WebGPU defaults for zero
// stencil faces and blend components. What wgpu-native aborts on answers an
// error instead: a value of an enum that names none, a depth-stencil format
// that names none, a depth write to Stencil8, and a write mask beyond the
// four channels.
func (d *device) CreateRenderPipeline(pipeline gfx.RenderPipeline, descriptor gfx.RenderPipelineDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	layout, err := stored(&d.pipelineLayouts, descriptor.Layout, "pipeline layout")
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.RenderPipelineDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Layout = layout
	if native.Vertex.Module, native.Vertex.EntryPoint, err = d.programmableStage(descriptor.Vertex.Module, gfx.ShaderStageFlagVertex, descriptor.Vertex.EntryPoint); err != nil {
		return err
	}
	var cv conversion
	buffers := vertexBufferLayouts(c, &cv, descriptor.Vertex.Buffers)
	native.Vertex.BufferCount = uintptr(len(buffers))
	native.Vertex.Buffers = addressOf(buffers)
	native.Primitive = wgpu.PrimitiveState{
		Topology:         tabled(&cv, primitiveTopologies, descriptor.Primitive.Topology, "primitive topology"),
		StripIndexFormat: numbered[wgpu.IndexFormat](&cv, descriptor.Primitive.StripIndexFormat, gfx.IndexFormatUint32, "strip index format"),
		FrontFace:        tabled(&cv, frontFaces, descriptor.Primitive.FrontFace, "front face"),
		CullMode:         tabled(&cv, cullModes, descriptor.Primitive.CullMode, "cull mode"),
		UnclippedDepth:   boolean[wgpu.Bool](descriptor.Primitive.UnclippedDepth),
	}
	if descriptor.DepthStencil.Format != gfx.TextureFormatUndefined {
		native.DepthStencil = wgpu.New[wgpu.DepthStencilState](c)
		*native.DepthStencil = depthStencilState(&cv, descriptor.DepthStencil)
	}
	native.Multisample = wgpu.MultisampleState{
		Count:                  max(descriptor.Multisample.Count, 1),
		Mask:                   uint32(descriptor.Multisample.Mask),
		AlphaToCoverageEnabled: boolean[wgpu.Bool](descriptor.Multisample.AlphaToCoverageEnabled),
	}
	if native.Multisample.Mask == 0 {
		native.Multisample.Mask = math.MaxUint32
	}
	if fragment := descriptor.Fragment; fragment.Module != (gfx.ShaderModule{}) {
		native.Fragment = wgpu.New[wgpu.FragmentState](c)
		if native.Fragment.Module, native.Fragment.EntryPoint, err = d.programmableStage(fragment.Module, gfx.ShaderStageFlagFragment, fragment.EntryPoint); err != nil {
			return err
		}
		targets := colorTargetStates(c, &cv, fragment.Targets)
		native.Fragment.TargetCount = uintptr(len(targets))
		native.Fragment.Targets = addressOf(targets)
	}
	if cv.err != nil {
		return cv.err
	}
	*d.renderPipelines.Grow(pipeline.Index()) = c.DeviceCreateRenderPipeline(d.handle, native)
	return d.lossError()
}

// vertexBufferLayouts answers gfx's vertex buffer layouts as wgpu-native's,
// in c's block, failing cv on what wgpu-native aborts on.
func vertexBufferLayouts(c *wgpu.Caller, cv *conversion, layouts []gfx.VertexBufferLayout) []wgpu.VertexBufferLayout {
	buffers := wgpu.Slice[wgpu.VertexBufferLayout](c, len(layouts))
	for index, layout := range layouts {
		attributes := wgpu.Slice[wgpu.VertexAttribute](c, len(layout.Attributes))
		for attribute, described := range layout.Attributes {
			attributes[attribute] = wgpu.VertexAttribute{
				Format:         tabled(cv, vertexFormats, described.Format, "vertex format"),
				Offset:         described.Offset,
				ShaderLocation: described.ShaderLocation,
			}
		}
		buffers[index] = wgpu.VertexBufferLayout{
			StepMode:       tabled(cv, vertexStepModes, layout.StepMode, "vertex step mode"),
			ArrayStride:    layout.ArrayStride,
			AttributeCount: uintptr(len(attributes)),
			Attributes:     addressOf(attributes),
		}
	}
	return buffers
}

// depthStencilState answers gfx's depth-stencil state as wgpu-native's,
// failing cv on what wgpu-native aborts on.
func depthStencilState(cv *conversion, state gfx.DepthStencilState) wgpu.DepthStencilState {
	if !knownFormat(state.Format) {
		cv.failf("a depth-stencil state of the format %d, which names none", state.Format)
	}
	if state.Format == gfx.TextureFormatStencil8 && state.DepthWriteEnabled {
		cv.failf("a depth write to the format Stencil8, which has no depth")
	}
	return wgpu.DepthStencilState{
		Format:              wgpu.TextureFormat(state.Format),
		DepthWriteEnabled:   boolean[wgpu.OptionalBool](state.DepthWriteEnabled),
		DepthCompare:        numbered[wgpu.CompareFunction](cv, state.DepthCompare, gfx.CompareFunctionAlways, "compare function"),
		StencilFront:        stencilFaceState(cv, state.StencilFront),
		StencilBack:         stencilFaceState(cv, state.StencilBack),
		StencilReadMask:     state.StencilReadMask,
		StencilWriteMask:    state.StencilWriteMask,
		DepthBias:           state.DepthBias,
		DepthBiasSlopeScale: state.DepthBiasSlopeScale,
		DepthBiasClamp:      state.DepthBiasClamp,
	}
}

// stencilFaceState answers gfx's stencil face as wgpu-native's, failing cv
// on what wgpu-native aborts on.
func stencilFaceState(cv *conversion, face gfx.StencilFaceState) wgpu.StencilFaceState {
	return wgpu.StencilFaceState{
		Compare:     numbered[wgpu.CompareFunction](cv, face.Compare, gfx.CompareFunctionAlways, "compare function"),
		FailOp:      numbered[wgpu.StencilOperation](cv, face.FailOp, gfx.StencilOperationDecrementWrap, "stencil operation"),
		DepthFailOp: numbered[wgpu.StencilOperation](cv, face.DepthFailOp, gfx.StencilOperationDecrementWrap, "stencil operation"),
		PassOp:      numbered[wgpu.StencilOperation](cv, face.PassOp, gfx.StencilOperationDecrementWrap, "stencil operation"),
	}
}

// colorTargetStates answers gfx's color targets as wgpu-native's, in c's
// block, failing cv on what wgpu-native aborts on. A zero format is no
// target there.
func colorTargetStates(c *wgpu.Caller, cv *conversion, targets []gfx.ColorTargetState) []wgpu.ColorTargetState {
	native := wgpu.Slice[wgpu.ColorTargetState](c, len(targets))
	for index, target := range targets {
		if target.Format != gfx.TextureFormatUndefined && !knownFormat(target.Format) {
			cv.failf("a color target of the format %d, which names none", target.Format)
		}
		if target.WriteMask&^gfx.ColorWriteFlagAll != 0 {
			cv.failf("a color target written in the channels %#x, beyond the four", target.WriteMask)
		}
		native[index] = wgpu.ColorTargetState{Format: wgpu.TextureFormat(target.Format), WriteMask: wgpu.ColorWriteMask(target.WriteMask)}
		if target.Blend != (gfx.BlendState{}) {
			native[index].Blend = wgpu.New[wgpu.BlendState](c)
			*native[index].Blend = wgpu.BlendState{Color: blendComponent(cv, target.Blend.Color), Alpha: blendComponent(cv, target.Blend.Alpha)}
		}
	}
	return native
}

// blendComponent answers gfx's blend component as wgpu-native's, failing cv
// on what wgpu-native aborts on.
func blendComponent(cv *conversion, component gfx.BlendComponent) wgpu.BlendComponent {
	return wgpu.BlendComponent{
		Operation: numbered[wgpu.BlendOperation](cv, component.Operation, gfx.BlendOperationMax, "blend operation"),
		SrcFactor: numbered[wgpu.BlendFactor](cv, component.SrcFactor, gfx.BlendFactorOneMinusConstant, "blend factor"),
		DstFactor: numbered[wgpu.BlendFactor](cv, component.DstFactor, gfx.BlendFactorOneMinusConstant, "blend factor"),
	}
}

// ReleaseRenderPipeline releases the pipeline stored at pipeline's index;
// wgpu-native keeps it while a submit using it lives.
func (d *device) ReleaseRenderPipeline(pipeline gfx.RenderPipeline) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.renderPipelines, pipeline.Index(), d.caller.RenderPipelineRelease)
}

// CreateComputePipeline creates wgpu-native's pipeline over the layout and
// module stored at the descriptor's indexes, with its override constants, and
// stores it at pipeline's index. An empty entry point is the module's one
// compute entry point, named to wgpu-native as reflected.
func (d *device) CreateComputePipeline(pipeline gfx.ComputePipeline, descriptor gfx.ComputePipelineDescriptor) error {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	if d.lost.Load() {
		return gfx.ErrDeviceLost
	}
	layout, err := stored(&d.pipelineLayouts, descriptor.Layout, "pipeline layout")
	if err != nil {
		return err
	}
	c := &d.caller
	c.Reset()
	native := wgpu.New[wgpu.ComputePipelineDescriptor](c)
	native.Label = c.String(descriptor.Label)
	native.Layout = layout
	if native.Compute.Module, native.Compute.EntryPoint, err = d.programmableStage(descriptor.Module, gfx.ShaderStageFlagCompute, descriptor.EntryPoint); err != nil {
		return err
	}
	constants := wgpu.Slice[wgpu.ConstantEntry](c, len(descriptor.Constants))
	index := 0
	for key, value := range descriptor.Constants {
		constants[index] = wgpu.ConstantEntry{Key: c.String(key), Value: value}
		index++
	}
	native.Compute.ConstantCount = uintptr(len(constants))
	native.Compute.Constants = addressOf(constants)
	*d.computePipelines.Grow(pipeline.Index()) = c.DeviceCreateComputePipeline(d.handle, native)
	return d.lossError()
}

// ReleaseComputePipeline releases the pipeline stored at pipeline's index;
// wgpu-native keeps it while a submit using it lives.
func (d *device) ReleaseComputePipeline(pipeline gfx.ComputePipeline) {
	d.mutex.Lock()
	defer d.mutex.Unlock()
	releaseAt(&d.computePipelines, pipeline.Index(), d.caller.ComputePipelineRelease)
}

// programmableStage answers the module stored at module's index, and the name
// of its entry point of stage named name, or of its one entry point of stage
// when name is empty, as reflected, copied into the device's Caller's block,
// under the device's mutex.
func (d *device) programmableStage(module gfx.ShaderModule, stage gfx.ShaderStageFlags, name string) (wgpu.ShaderModule, wgpu.StringView, error) {
	slot, entryPoint, err := d.entryPoint(module, stage, name)
	if err != nil {
		return 0, wgpu.StringView{}, err
	}
	return slot.handle, d.caller.String(entryPoint.Name), nil
}
