package shaderreflection_test

import (
	"reflect"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/shaderreflection"
	"github.com/dvoyni/cog/plugins/gfx"
)

func TestInvalidWGSLAnswersNagasError(t *testing.T) {
	if _, err := shaderreflection.Reflect("fn broken( {"); err == nil {
		t.Error("Reflect answered no error for WGSL that does not parse")
	}
}

func TestEveryBindingAModuleDeclaresIsReflectedByNameWithTheEntryPointsThatUseIt(t *testing.T) {
	module := mustReflect(t, namedBindingsWGSL)

	bindings := module.Bindings()

	if !reflect.DeepEqual(bindings, namedBindings) {
		t.Errorf("the bindings are\n%+v\nwant\n%+v", bindings, namedBindings)
	}
	bindings[0].Type.Members[0].Name = "changed"
	bindings[1].Type.Members[1].Type.Element.Size = 7
	bindings[0].EntryPoints[0] = "changed"
	if again := module.Bindings(); !reflect.DeepEqual(again, namedBindings) {
		t.Errorf("after the first answer's slices changed, the bindings are\n%+v\nwant\n%+v", again, namedBindings)
	}
}

func TestABindingsTypeIsDescribedToItsEveryMemberAndElement(t *testing.T) {
	bindings := mustReflect(t, nestedTypesWGSL).Bindings()

	if len(bindings) != 2 {
		t.Fatalf("the bindings are %+v, want rows and scene", bindings)
	}
	if !reflect.DeepEqual(bindings[0].Type, rowsType) {
		t.Errorf("rows' type is\n%+v\nwant\n%+v", bindings[0].Type, rowsType)
	}
	if !reflect.DeepEqual(bindings[1].Type, sceneType) {
		t.Errorf("scene's type is\n%+v\nwant\n%+v", bindings[1].Type, sceneType)
	}
}

func TestEveryEntryPointAModuleDeclaresIsReflectedWithItsStageInOrder(t *testing.T) {
	entryPoints := mustReflect(t, namedBindingsWGSL).ShaderEntryPoints()

	want := []gfx.ShaderEntryPoint{
		{Name: "vs", Stage: gfx.ShaderStageFlagVertex},
		{Name: "fs", Stage: gfx.ShaderStageFlagFragment},
		{Name: "tally", Stage: gfx.ShaderStageFlagCompute},
	}
	if !reflect.DeepEqual(entryPoints, want) {
		t.Errorf("the entry points are %+v, want %+v", entryPoints, want)
	}
}

func TestAVertexEntryPointsInputsAreFoundByNameOrAsTheOnlyOne(t *testing.T) {
	module := mustReflect(t, vertexInputsWGSL)
	want := []gfx.VertexInput{
		{Location: 0, Type: gfx.ScalarTypeFloat32, Components: 2},
		{Location: 1, Type: gfx.ScalarTypeFloat32, Components: 1},
		{Location: 2, Type: gfx.ScalarTypeSint32, Components: 1},
	}

	for _, name := range []string{"corner", ""} {
		entryPoint, err := module.EntryPoint(gfx.ShaderStageFlagVertex, name)
		if err != nil || !reflect.DeepEqual(entryPoint.VertexInputs, want) {
			t.Errorf("EntryPoint(vertex, %q) answered %+v, %v, want the inputs %+v", name, entryPoint, err, want)
		}
	}
	if _, err := module.EntryPoint(gfx.ShaderStageFlagVertex, "paint"); err == nil || !strings.Contains(err.Error(), "vertex") {
		t.Errorf("EntryPoint(vertex, \"paint\") answered %v for the fragment entry point paint, want an error naming the stage", err)
	}
}

func TestAnEmptyNameAmongSeveralEntryPointsOfTheStageAnswersAnError(t *testing.T) {
	module := mustReflect(t, pickingWGSL)

	if _, err := module.EntryPoint(gfx.ShaderStageFlagCompute, ""); err == nil || !strings.Contains(err.Error(), "more than one compute entry point") {
		t.Errorf("EntryPoint(compute, \"\") answered %v for a module of two compute entry points, want an error naming the stage", err)
	}
}

func TestEachBindingIsLaidOutAsTheEntryWebGPUsAutoLayoutHolds(t *testing.T) {
	module := mustReflect(t, bindingsWGSL)
	mix := mustFind(t, module, gfx.ShaderStageFlagCompute, "mix")

	want := []gfx.BindGroupLayoutDescriptor{{}, {Entries: bindingsLayout}}
	if groups := shaderreflection.GroupLayouts(mix); !reflect.DeepEqual(groups, want) {
		t.Errorf("the group layouts are\n%+v\nwant\n%+v", groups, want)
	}
}

func TestAnF32TextureIsLaidOutFilterableOnlyWhenSampled(t *testing.T) {
	module := mustReflect(t, pickingWGSL)

	for name, want := range map[string]gfx.TextureSampleType{"load": gfx.TextureSampleTypeUnfilterableFloat, "sample": gfx.TextureSampleTypeFloat} {
		groups := shaderreflection.GroupLayouts(mustFind(t, module, gfx.ShaderStageFlagCompute, name))
		if sampleType := groups[0].Entries[0].Texture.SampleType; sampleType != want {
			t.Errorf("%s lays its picture out of sample type %v, want %v", name, sampleType, want)
		}
	}
}

func TestABindingBothStagesUseIsLaidOutVisibleToBoth(t *testing.T) {
	module := mustReflect(t, sharedWGSL)
	vertex := mustFind(t, module, gfx.ShaderStageFlagVertex, "")
	fragment := mustFind(t, module, gfx.ShaderStageFlagFragment, "")

	want := []gfx.BindGroupLayoutDescriptor{{Entries: []gfx.BindGroupLayoutEntry{{
		Binding:    0,
		Visibility: gfx.ShaderStageFlagVertex | gfx.ShaderStageFlagFragment,
		Buffer:     gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16},
	}}}}
	if groups := shaderreflection.GroupLayouts(vertex, fragment); !reflect.DeepEqual(groups, want) {
		t.Errorf("the group layouts are\n%+v\nwant\n%+v", groups, want)
	}
}

// mustReflect answers the reflection of source, failing the test when it
// answers an error.
func mustReflect(t *testing.T, source string) shaderreflection.Module {
	t.Helper()
	module, err := shaderreflection.Reflect(source)
	if err != nil {
		t.Fatalf("Reflect answered %v", err)
	}
	return module
}

// mustFind answers module's entry point of stage named name, failing the test
// when there is none.
func mustFind(t *testing.T, module shaderreflection.Module, stage gfx.ShaderStageFlags, name string) *shaderreflection.EntryPoint {
	t.Helper()
	entryPoint, err := module.EntryPoint(stage, name)
	if err != nil {
		t.Fatalf("EntryPoint answered %v", err)
	}
	return entryPoint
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
// group 1, each binding at its type's minimum size.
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

// namedBindingsWGSL declares a binding of each kind and view dimension,
// several used by no entry point, and a uniform block its fragment entry
// point uses only through the function it calls.
const namedBindingsWGSL = `
struct Camera {
	viewProjection: mat4x4f,
	position: vec3f,
	exposure: f32,
}

struct Lights {
	count: u32,
	colors: array<vec4f>,
}

@group(0) @binding(0) var<uniform> camera: Camera;
@group(0) @binding(1) var<storage, read> lights: Lights;
@group(0) @binding(2) var<storage, read_write> counts: array<u32>;
@group(1) @binding(0) var line: texture_1d<f32>;
@group(1) @binding(1) var picture: texture_2d<f32>;
@group(1) @binding(2) var layers: texture_2d_array<i32>;
@group(1) @binding(3) var sky: texture_cube<f32>;
@group(1) @binding(4) var skies: texture_cube_array<f32>;
@group(1) @binding(5) var volume: texture_3d<u32>;
@group(1) @binding(6) var samples: texture_multisampled_2d<f32>;
@group(1) @binding(7) var shadow: texture_depth_2d;
@group(1) @binding(8) var filtering: sampler;
@group(1) @binding(9) var comparing: sampler_comparison;
@group(2) @binding(0) var written: texture_storage_2d<rgba8unorm, write>;

fn expose(color: vec4f) -> vec4f {
	return color * camera.exposure;
}

@vertex
fn vs(@location(0) position: vec3f) -> @builtin(position) vec4f {
	return camera.viewProjection * vec4f(position, 1);
}

@fragment
fn fs() -> @location(0) vec4f {
	let lit = textureSampleCompare(shadow, comparing, vec2f(0.5), 0.5);
	return expose(textureSample(picture, filtering, vec2f(0.5)) * lit);
}

@compute @workgroup_size(1)
fn tally() {
	counts[0] = lights.count + u32(textureLoad(layers, vec2u(0), 0, 0).r);
	textureStore(written, vec2u(0), lights.colors[0]);
}
`

// nestedTypesWGSL binds a runtime-sized array of a struct holding a struct,
// as canvas's rows, and a uniform block of fixed arrays, a light list and a
// skin's joints.
const nestedTypesWGSL = `
struct Argument {
	tint: vec4f,
	strength: f32,
}

struct Row {
	transform: mat3x2f,
	layer: u32,
	argument: Argument,
}

struct Light {
	position: vec3f,
	range: f32,
}

struct Scene {
	lights: array<Light, 16>,
	joints: array<mat4x4f, 64>,
	count: u32,
}

@group(0) @binding(0) var<storage, read> rows: array<Row>;
@group(0) @binding(1) var<uniform> scene: Scene;

@compute @workgroup_size(1)
fn tally() {
	_ = rows[0].argument.strength + scene.lights[0].range + scene.joints[0][0].x + f32(scene.count);
}
`

// argumentType, rowType, lightType, rowsType and sceneType are
// nestedTypesWGSL's types as WGSL lays them out.
var (
	argumentType = gfx.ShaderType{Size: 32, Members: []gfx.ShaderStructMember{
		{Name: "tint", Type: gfx.ShaderType{Size: 16}},
		{Name: "strength", Offset: 16, Type: gfx.ShaderType{Size: 4}},
	}}
	rowType = gfx.ShaderType{Size: 64, Members: []gfx.ShaderStructMember{
		{Name: "transform", Type: gfx.ShaderType{Size: 24}},
		{Name: "layer", Offset: 24, Type: gfx.ShaderType{Size: 4}},
		{Name: "argument", Offset: 32, Type: argumentType},
	}}
	lightType = gfx.ShaderType{Size: 16, Members: []gfx.ShaderStructMember{
		{Name: "position", Type: gfx.ShaderType{Size: 12}},
		{Name: "range", Offset: 12, Type: gfx.ShaderType{Size: 4}},
	}}
	rowsType  = gfx.ShaderType{Size: 64, Element: &rowType, ElementStride: 64}
	sceneType = gfx.ShaderType{Size: 4368, Members: []gfx.ShaderStructMember{
		{Name: "lights", Type: gfx.ShaderType{Size: 256, Element: &lightType, ElementCount: 16, ElementStride: 16}},
		{Name: "joints", Offset: 256, Type: gfx.ShaderType{Size: 4096, Element: &gfx.ShaderType{Size: 64}, ElementCount: 64, ElementStride: 64}},
		{Name: "count", Offset: 4352, Type: gfx.ShaderType{Size: 4}},
	}}
)

// namedBindings are namedBindingsWGSL's bindings as named reflection answers
// them, a buffer's type as WGSL lays it out, a runtime-sized array counting
// one element.
var namedBindings = []gfx.ShaderBinding{
	{
		Name:   "camera",
		Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 80},
		Type: gfx.ShaderType{Size: 80, Members: []gfx.ShaderStructMember{
			{Name: "viewProjection", Offset: 0, Type: gfx.ShaderType{Size: 64}},
			{Name: "position", Offset: 64, Type: gfx.ShaderType{Size: 12}},
			{Name: "exposure", Offset: 76, Type: gfx.ShaderType{Size: 4}},
		}},
		EntryPoints: []string{"vs", "fs"},
	},
	{
		Name:    "lights",
		Binding: 1,
		Buffer:  gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeReadOnlyStorage, MinBindingSize: 32},
		Type: gfx.ShaderType{Size: 32, Members: []gfx.ShaderStructMember{
			{Name: "count", Offset: 0, Type: gfx.ShaderType{Size: 4}},
			{Name: "colors", Offset: 16, Type: gfx.ShaderType{Size: 16, Element: &gfx.ShaderType{Size: 16}, ElementStride: 16}},
		}},
		EntryPoints: []string{"tally"},
	},
	{
		Name:        "counts",
		Binding:     2,
		Buffer:      gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeStorage, MinBindingSize: 4},
		Type:        gfx.ShaderType{Size: 4, Element: &gfx.ShaderType{Size: 4}, ElementStride: 4},
		EntryPoints: []string{"tally"},
	},
	{Name: "line", Group: 1, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension1D}},
	{
		Name:        "picture",
		Group:       1,
		Binding:     1,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension2D},
		EntryPoints: []string{"fs"},
	},
	{
		Name:        "layers",
		Group:       1,
		Binding:     2,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeSint, ViewDimension: gfx.TextureViewDimension2DArray},
		EntryPoints: []string{"tally"},
	},
	{Name: "sky", Group: 1, Binding: 3, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimensionCube}},
	{Name: "skies", Group: 1, Binding: 4, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimensionCubeArray}},
	{Name: "volume", Group: 1, Binding: 5, Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeUint, ViewDimension: gfx.TextureViewDimension3D}},
	{
		Name:    "samples",
		Group:   1,
		Binding: 6,
		Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeUnfilterableFloat, ViewDimension: gfx.TextureViewDimension2D, Multisampled: true},
	},
	{
		Name:        "shadow",
		Group:       1,
		Binding:     7,
		Texture:     gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeDepth, ViewDimension: gfx.TextureViewDimension2D},
		EntryPoints: []string{"fs"},
	},
	{Name: "filtering", Group: 1, Binding: 8, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}, EntryPoints: []string{"fs"}},
	{Name: "comparing", Group: 1, Binding: 9, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeComparison}, EntryPoints: []string{"fs"}},
	{
		Name:  "written",
		Group: 2,
		StorageTexture: gfx.StorageTextureBindingLayout{
			Access: gfx.StorageTextureAccessWriteOnly, Format: gfx.TextureFormatRGBA8Unorm, ViewDimension: gfx.TextureViewDimension2D,
		},
		EntryPoints: []string{"tally"},
	},
}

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

// vertexInputsWGSL's one vertex entry point reads a structure of a vec2f at
// location 0, an f32 at location 1 and the vertex index, an i32 at location
// 2, and the instance index.
const vertexInputsWGSL = `
struct Corner {
	@location(0) position: vec2f,
	@location(1) shade: f32,
	@builtin(vertex_index) index: u32,
}

@vertex
fn corner(corner: Corner, @location(2) layer: i32, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
	return vec4f(corner.position * corner.shade, f32(layer) + f32(corner.index + instance), 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1);
}
`
