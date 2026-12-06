//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative

import (
	"reflect"
	"testing"
	"unsafe"

	"github.com/dvoyni/cog/plugins/gfx"
)

// The shaders and layouts below are the gogpu plugin's tests', whose
// reflected layouts this plugin's are to match.

// bindingsWGSL uses a binding of each kind WebGPU's "auto" layout tells
// apart, all in group 1, group 0 skipped.
const bindingsWGSL = `
@group(1) @binding(0) var<uniform> scale: vec4f;
@group(1) @binding(1) var<storage, read> source: array<f32>;
@group(1) @binding(2) var<storage, read_write> destination: array<f32>;
@group(1) @binding(3) var depth: texture_depth_2d;
@group(1) @binding(4) var comparing: sampler_comparison;
@group(1) @binding(5) var written: texture_storage_2d<r32float, write>;

@compute @workgroup_size(1)
fn mix() {
	let compared = textureSampleCompareLevel(depth, comparing, vec2f(0.5), 0.5);
	destination[0] = source[0] * scale.x + compared;
	textureStore(written, vec2u(0), vec4f(compared));
}
`

// bindingsLayout is the layout WebGPU's "auto" builds of bindingsWGSL's
// group 1, each binding at its type's minimum size, as the gogpu plugin's
// tests hold it.
var bindingsLayout = []gfx.BindGroupLayoutEntry{
	{Binding: 0, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16}},
	{Binding: 1, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeReadOnlyStorage, MinBindingSize: 4}},
	{Binding: 2, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage, MinBindingSize: 4}},
	{Binding: 3, Visibility: gfx.ShaderStageFlagCompute, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeDepth, ViewDimension: gfx.TextureViewDimension2D}},
	{Binding: 4, Visibility: gfx.ShaderStageFlagCompute, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeComparison}},
	{Binding: 5, Visibility: gfx.ShaderStageFlagCompute, StorageTexture: gfx.StorageTextureBindingLayout{
		Access: gfx.StorageTextureAccessWriteOnly, Format: gfx.TextureFormatR32Float, ViewDimension: gfx.TextureViewDimension2D,
	}},
}

// pickingWGSL picks a texel of binding 0 into binding 1: load loads it,
// and sample samples it with binding 2 through a function.
const pickingWGSL = `
@group(0) @binding(0) var picture: texture_2d<f32>;
@group(0) @binding(1) var<storage, read_write> picked: f32;
@group(0) @binding(2) var picker: sampler;

fn pick(image: texture_2d<f32>, picking: sampler) -> f32 {
	return textureSampleLevel(image, picking, vec2f(0), 0).r;
}

@compute @workgroup_size(1)
fn load() {
	picked = textureLoad(picture, vec2u(0), 0).r;
}

@compute @workgroup_size(1)
fn sample() {
	picked = pick(picture, picker);
}
`

// sharedWGSL reads binding 0 from both its stages.
const sharedWGSL = `
@group(0) @binding(0) var<uniform> tint: vec4f;

@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));
	return vec4f(corners[index] * tint.a, 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return tint;
}
`

// coveringWGSL covers a target with the texel of binding 1 that binding 2
// samples at each pixel, from a vertex buffer of corners.
const coveringWGSL = `
@group(0) @binding(1) var picture: texture_2d<f32>;
@group(0) @binding(2) var picker: sampler;

@vertex
fn corner(@location(0) position: vec2f) -> @builtin(position) vec4f {
	return vec4f(position, 0, 1);
}

@fragment
fn paint(@builtin(position) position: vec4f) -> @location(0) vec4f {
	return textureSample(picture, picker, position.xy / 4);
}
`

// TestTheLayoutsReflectedAreTheGogpuPluginsForItsShaders reflects each
// shader as the module at index 0, through a handle the test makes, as only
// gfx makes its handles, and the zero one is no fragment module.
func TestTheLayoutsReflectedAreTheGogpuPluginsForItsShaders(t *testing.T) {
	d, _ := newDevice(t)
	// module is the handle of index 0 and generation 1, as gfx's first.
	module := *(*gfx.ShaderModule)(unsafe.Pointer(&[2]uint32{0, 1}))
	if module == (gfx.ShaderModule{}) || module.Index() != 0 {
		t.Fatalf("the handle made is %+v, want index 0 and generation 1: gfx's handles changed shape", module)
	}
	computeStage, fragmentStage := gfx.ShaderStageFlagCompute, gfx.ShaderStageFlagFragment
	filterable := gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension2D}
	unfilterable := gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeUnfilterableFloat, ViewDimension: gfx.TextureViewDimension2D}
	picked := gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage, MinBindingSize: 4}
	filtering := gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}
	for name, test := range map[string]struct {
		wgsl string
		// entryPoint is the compute entry point reflected; empty, the
		// module's vertex and fragment entry points are.
		entryPoint string
		want       []gfx.BindGroupLayoutDescriptor
	}{
		"every kind, group 0 skipped": {bindingsWGSL, "mix", []gfx.BindGroupLayoutDescriptor{{}, {Entries: bindingsLayout}}},
		"an f32 texture loaded": {pickingWGSL, "load", []gfx.BindGroupLayoutDescriptor{{Entries: []gfx.BindGroupLayoutEntry{
			{Binding: 0, Visibility: computeStage, Texture: unfilterable},
			{Binding: 1, Visibility: computeStage, Buffer: picked},
		}}}},
		"an f32 texture sampled through a function": {pickingWGSL, "sample", []gfx.BindGroupLayoutDescriptor{{Entries: []gfx.BindGroupLayoutEntry{
			{Binding: 0, Visibility: computeStage, Texture: filterable},
			{Binding: 1, Visibility: computeStage, Buffer: picked},
			{Binding: 2, Visibility: computeStage, Sampler: filtering},
		}}}},
		"a binding both stages use": {sharedWGSL, "", []gfx.BindGroupLayoutDescriptor{{Entries: []gfx.BindGroupLayoutEntry{{
			Binding: 0, Visibility: gfx.ShaderStageFlagVertex | fragmentStage,
			Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16},
		}}}}},
		"a texture the fragment stage samples": {coveringWGSL, "", []gfx.BindGroupLayoutDescriptor{{Entries: []gfx.BindGroupLayoutEntry{
			{Binding: 1, Visibility: fragmentStage, Texture: filterable},
			{Binding: 2, Visibility: fragmentStage, Sampler: filtering},
		}}}},
	} {
		if err := d.CreateShaderModule(module, gfx.ShaderModuleDescriptor{WGSL: test.wgsl}); err != nil {
			t.Fatalf("%s: CreateShaderModule answered %v", name, err)
		}
		var groups []gfx.BindGroupLayoutDescriptor
		var err error
		if test.entryPoint != "" {
			groups, err = d.ReflectComputePipelineLayout(gfx.ComputePipelineDescriptor{Module: module, EntryPoint: test.entryPoint})
		} else {
			groups, err = d.ReflectRenderPipelineLayout(gfx.RenderPipelineDescriptor{Vertex: gfx.VertexState{Module: module}, Fragment: gfx.FragmentState{Module: module}})
		}
		d.ReleaseShaderModule(module)
		if err != nil || !reflect.DeepEqual(groups, test.want) {
			t.Errorf("%s: the layouts reflected are\n%+v, %v\nwant the gogpu plugin's\n%+v", name, groups, err, test.want)
		}
	}
}
