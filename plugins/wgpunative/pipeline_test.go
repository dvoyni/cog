//go:build (windows || linux || darwin) && (amd64 || arm64)

package wgpunative_test

import (
	"errors"
	"fmt"
	"reflect"
	"runtime"
	"strings"
	"testing"

	"github.com/dvoyni/cog/libs/shaderreflection"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/wgpunative"
)

// Each test below fails on any error logged, as wgpu-native logs a
// descriptor it refuses, unless it takes the errors it expects.

func TestAShaderModuleIsCreatedFromValidWGSL(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{Label: "bindings", WGSL: wgpunative.BindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v for valid WGSL", err)
			return
		}
		device.ReleaseShaderModule(module)
	})
}

func TestInvalidWGSLAnswersNagasErrorNamingTheProblemAndLogsNothing(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		_, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: "fn value() -> f32 { return undeclared; }"})
		if err == nil || !strings.Contains(err.Error(), "undeclared") {
			t.Errorf("CreateShaderModule answered %v for WGSL returning an undeclared identifier, not an error naming it", err)
		}
	})
}

func TestABindGroupIsCreatedOverItsLayoutAndThePipelineLayoutHoldingIt(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		layout, err := device.CreateBindGroupLayout(sampledLayout)
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
			return
		}
		defer device.ReleaseBindGroupLayout(layout)
		pipelineLayout, err := device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: []gfx.BindGroupLayout{layout}})
		if err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		} else {
			device.ReleasePipelineLayout(pipelineLayout)
		}
		entries, release := createSampledResources(t, device)
		defer release()
		group, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries})
		if err != nil {
			t.Errorf("CreateBindGroup answered %v for the resources its layout describes", err)
		} else {
			device.ReleaseBindGroup(group)
		}
	})
}

func TestABufferBoundWithoutTheUsageItsLayoutNeedsIsLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		layout, err := device.CreateBindGroupLayout(sampledLayout)
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
			return
		}
		defer device.ReleaseBindGroupLayout(layout)
		entries, release := createSampledResources(t, device)
		defer release()
		storage, err := device.CreateBuffer(gfx.BufferDescriptor{Size: 16, Usage: gfx.BufferUsageFlagStorage})
		if err != nil {
			t.Errorf("CreateBuffer answered %v", err)
			return
		}
		defer device.ReleaseBuffer(storage)
		entries[0].Buffer = storage
		if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: layout, Entries: entries}); err != nil {
			t.Errorf("CreateBindGroup answered %v, want the validation error logged", err)
		}
	})
	if logged := h.takeLogged(); len(logged) != 1 {
		t.Errorf("a storage buffer bound where the layout holds a uniform one logged %v, want one error", logged)
	}
}

// TestAComputePipelineIsCreatedOverTheLayoutReflectedAndOverAnExplicitOne
// binds a resource of each kind over the layout reflected, as wgpu-native
// refuses a bind group whose resources its layout does not describe.
func TestAComputePipelineIsCreatedOverTheLayoutReflectedAndOverAnExplicitOne(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: wgpunative.BindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
			return
		}
		reflected, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, EntryPoint: "mix"})
		if err != nil {
			t.Errorf("CreateComputePipeline answered %v over the layout reflected", err)
		}
		comparing, err := device.CreateSampler(gfx.SamplerDescriptor{Compare: gfx.CompareFunctionLess})
		if err != nil {
			t.Errorf("CreateSampler answered %v", err)
		}
		if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: device.ComputePipelineBindGroupLayout(reflected, 1), Entries: []gfx.BindGroupEntry{
			{Binding: 0, Buffer: createBuffer(t, device, 16, gfx.BufferUsageFlagUniform)},
			{Binding: 1, Buffer: createBuffer(t, device, 4, gfx.BufferUsageFlagStorage)},
			{Binding: 2, Buffer: createBuffer(t, device, 4, gfx.BufferUsageFlagStorage), Offset: 0, Size: 4},
			{Binding: 3, TextureView: createView(t, device, gfx.TextureFormatDepth32Float, gfx.TextureUsageFlagTextureBinding)},
			{Binding: 4, Sampler: comparing},
			{Binding: 5, TextureView: createView(t, device, gfx.TextureFormatR32Float, gfx.TextureUsageFlagStorageBinding)},
		}}); err != nil {
			t.Errorf("CreateBindGroup answered %v over the layout reflected", err)
		}

		empty, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v for an empty layout", err)
		}
		used, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: wgpunative.BindingsLayout})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v for bindingsLayout", err)
		}
		layout, err := device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: []gfx.BindGroupLayout{empty, used}})
		if err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		}
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Layout: layout, Module: module, EntryPoint: "mix"}); err != nil {
			t.Errorf("CreateComputePipeline answered %v over an explicit layout", err)
		}
	})
}

func TestAnF32TextureIsReflectedFilterableOnlyWhenSampled(t *testing.T) {
	for entryPoint, sampled := range map[string]bool{"load": false, "sample": true} {
		t.Run(entryPoint, func(t *testing.T) {
			h := newHarness(t)
			h.mustSpawn(nil, nil)

			h.readDevice(func(device gfx.Device) {
				module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: wgpunative.PickingWGSL})
				if err != nil {
					t.Errorf("CreateShaderModule answered %v", err)
				}
				pipeline, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, EntryPoint: entryPoint})
				if err != nil {
					t.Errorf("CreateComputePipeline answered %v", err)
				}
				view := createView(t, device, gfx.TextureFormatR32Float, gfx.TextureUsageFlagTextureBinding)
				entries := []gfx.BindGroupEntry{{Binding: 0, TextureView: view}, {Binding: 1, Buffer: createBuffer(t, device, 4, gfx.BufferUsageFlagStorage)}}
				if sampled {
					sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
					if err != nil {
						t.Errorf("CreateSampler answered %v", err)
					}
					entries = append(entries, gfx.BindGroupEntry{Binding: 2, Sampler: sampler})
				}
				if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: device.ComputePipelineBindGroupLayout(pipeline, 0), Entries: entries}); err != nil {
					t.Errorf("CreateBindGroup answered %v, want any validation error logged", err)
				}
			})
			logged := h.takeLogged()
			switch {
			case sampled && (len(logged) != 1 || !strings.Contains(logged[0].Error(), "filterable: true")):
				t.Errorf("an R32Float view bound where the layout says filterable logged %v, want one error naming the filterable sample type expected", logged)
			case !sampled && len(logged) != 0:
				t.Errorf("an R32Float view bound where the layout says unfilterable logged %v", logged)
			}
		})
	}
}

func TestEveryBindingAModuleDeclaresIsAnsweredByNameWithTheEntryPointsThatUseIt(t *testing.T) {
	reflected, err := shaderreflection.Reflect(namedBindingsWGSL)
	if err != nil {
		t.Fatalf("Reflect answered %v", err)
	}
	want := reflected.Bindings()
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: namedBindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}

		bindings, err := device.ShaderModuleBindings(module)

		if err != nil {
			t.Errorf("ShaderModuleBindings answered %v", err)
		}
		if !reflect.DeepEqual(bindings, want) {
			t.Errorf("the bindings are\n%+v\nwant libs/shaderreflection's\n%+v", bindings, want)
		}
		bindings[0].Type.Members[0].Name = "changed"
		bindings[0].EntryPoints[0] = "changed"
		if again, _ := device.ShaderModuleBindings(module); !reflect.DeepEqual(again, want) {
			t.Errorf("after the first answer's slices changed, the bindings are\n%+v\nwant\n%+v", again, want)
		}
	})
}

func TestEveryEntryPointAModuleDeclaresIsAnsweredWithItsStage(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: namedBindingsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}

		entryPoints, err := device.ShaderModuleEntryPoints(module)

		want := []gfx.ShaderEntryPoint{
			{Name: "vs", Stage: gfx.ShaderStageFlagVertex},
			{Name: "fs", Stage: gfx.ShaderStageFlagFragment},
			{Name: "tally", Stage: gfx.ShaderStageFlagCompute},
		}
		if err != nil || !reflect.DeepEqual(entryPoints, want) {
			t.Errorf("ShaderModuleEntryPoints answered %+v, %v, want %+v", entryPoints, err, want)
		}
	})
}

func TestAVertexEntryPointsInputsAreAnsweredByNameOrAsTheOnlyOne(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: vertexInputsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		want := []gfx.VertexInput{
			{Location: 0, Type: gfx.ScalarTypeFloat32, Components: 2},
			{Location: 1, Type: gfx.ScalarTypeFloat32, Components: 1},
			{Location: 2, Type: gfx.ScalarTypeSint32, Components: 1},
		}

		for _, entryPoint := range []string{"corner", ""} {
			inputs, err := device.ShaderModuleVertexInputs(module, entryPoint)
			if err != nil || !reflect.DeepEqual(inputs, want) {
				t.Errorf("ShaderModuleVertexInputs(%q) answered %+v, %v, want %+v", entryPoint, inputs, err, want)
			}
		}
		if _, err := device.ShaderModuleVertexInputs(module, "paint"); err == nil {
			t.Error("ShaderModuleVertexInputs answered no error for the fragment entry point paint")
		}
	})
}

func TestARenderPipelineIsCreatedOverAnExplicitLayoutAndOverTheOneReflected(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		group, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{{
			Binding:    0,
			Visibility: gfx.ShaderStageFlagVertex | gfx.ShaderStageFlagFragment,
			Buffer:     gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16},
		}}})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		reflected := createRenderPipeline(t, device, wgpunative.SharedWGSL, nil, nil, nil)
		createRenderPipeline(t, device, wgpunative.SharedWGSL, []gfx.BindGroupLayout{group}, nil, nil)
		uniform := createBuffer(t, device, 16, gfx.BufferUsageFlagUniform)
		if _, err := device.CreateBindGroup(gfx.BindGroupDescriptor{
			Layout: device.RenderPipelineBindGroupLayout(reflected, 0), Entries: []gfx.BindGroupEntry{{Binding: 0, Buffer: uniform}},
		}); err != nil {
			t.Errorf("CreateBindGroup answered %v over the layout reflected", err)
		}
	})
}

// TestARenderPipelineOverALayoutHidingABindingFromAStageThatUsesItIsLogged
// shows that wgpu-native checks a pipeline's layout against its shaders, so
// a pipeline created over a layout reflected without an error logged is over
// one that matches them.
func TestARenderPipelineOverALayoutHidingABindingFromAStageThatUsesItIsLogged(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		group, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{{
			Binding:    0,
			Visibility: gfx.ShaderStageFlagFragment,
			Buffer:     gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 16},
		}}})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		createRenderPipeline(t, device, wgpunative.SharedWGSL, []gfx.BindGroupLayout{group}, nil, nil)
	})
	if logged := h.takeLogged(); len(logged) != 1 {
		t.Errorf("a pipeline whose vertex stage reads a binding its layout shows the fragment stage alone logged %v, want one error", logged)
	}
}

func TestAnEmptyEntryPointIsTheModulesOneOfItsStage(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		triangle, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: triangleWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		_, err = device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
			Vertex: gfx.VertexState{Module: triangle},
			Fragment: gfx.FragmentState{Module: triangle, Targets: []gfx.ColorTargetState{{
				Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
			}}},
		})
		if err != nil {
			t.Errorf("CreateRenderPipeline answered %v for empty entry points of a module of one vertex and one fragment entry point", err)
		}
		squares, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: squaresWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: squares}); err != nil {
			t.Errorf("CreateComputePipeline answered %v for an empty entry point of a module of one compute entry point", err)
		}
	})
}

// TestAModuleLabelledWithAColonMakesAPipelineOfAFragmentStage creates a
// pipeline of a module labelled as render labels its modules, with a colon
// and no slash, which DX12's DXC failed to compile as it read the label as
// a file's name: on Windows it asks for DX12. The harness fails the test on
// the error logged.
func TestAModuleLabelledWithAColonMakesAPipelineOfAFragmentStage(t *testing.T) {
	h := newHarness(t)
	config := &wgpunative.Config{}
	if runtime.GOOS == "windows" {
		config.Backend = gfx.BackendDX12
	}
	h.mustSpawn(nil, config)

	h.readDevice(func(device gfx.Device) {
		triangle, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{Label: "render shader 0.1: triangle.wgsl", WGSL: triangleWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
			Vertex: gfx.VertexState{Module: triangle},
			Fragment: gfx.FragmentState{Module: triangle, Targets: []gfx.ColorTargetState{{
				Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
			}}},
		}); err != nil {
			t.Errorf("CreateRenderPipeline answered %v", err)
		}
	})
}

func TestAPipelinesVertexBuffersAreCheckedAgainstTheInputsReflected(t *testing.T) {
	position := gfx.VertexAttribute{Format: gfx.VertexFormatFloat32x2, ShaderLocation: 0}
	shade := gfx.VertexAttribute{Format: gfx.VertexFormatFloat32, Offset: 8, ShaderLocation: 1}
	layer := gfx.VertexAttribute{Format: gfx.VertexFormatSint32, Offset: 12, ShaderLocation: 2}
	tests := map[string]struct {
		attributes []gfx.VertexAttribute
		// named is what the error names, empty when there is none.
		named string
	}{
		"every input fed":                 {[]gfx.VertexAttribute{position, shade, layer}, ""},
		"a member's vector unfed":         {[]gfx.VertexAttribute{shade, layer}, "location 0 feeds the shader's input vec2<f32>"},
		"a member's scalar unfed":         {[]gfx.VertexAttribute{position, layer}, "location 1 feeds the shader's input f32"},
		"an argument's integer fed float": {[]gfx.VertexAttribute{position, shade, {Format: gfx.VertexFormatFloat32, Offset: 12, ShaderLocation: 2}}, "cannot feed the shader's input i32"},
	}
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: vertexInputsWGSL})
		if err != nil {
			t.Errorf("CreateShaderModule answered %v", err)
			return
		}
		defer device.ReleaseShaderModule(module)
		for name, test := range tests {
			pipeline, err := device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
				Vertex: gfx.VertexState{Module: module, Buffers: []gfx.VertexBufferLayout{{ArrayStride: 16, Attributes: test.attributes}}},
				Fragment: gfx.FragmentState{Module: module, Targets: []gfx.ColorTargetState{{
					Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
				}}},
			})
			switch {
			case test.named == "" && err != nil:
				t.Errorf("%s: CreateRenderPipeline answered %v", name, err)
			case test.named != "" && (!errors.Is(err, gfx.ErrVertexMismatch) || !strings.Contains(err.Error(), test.named)):
				t.Errorf("%s: CreateRenderPipeline answered %v, want ErrVertexMismatch naming %q", name, err, test.named)
			}
			if err == nil {
				device.ReleaseRenderPipeline(pipeline)
			}
		}
	})
}

// TestEveryVertexFormatFeedsAnInputOfItsType feeds each format to a vec4 of
// each scalar type until gfx takes one: wgpu-native refuses a format whose
// type is not the input's, so a format converted to another type is logged.
func TestEveryVertexFormatFeedsAnInputOfItsType(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		var modules []gfx.ShaderModule
		for _, scalar := range []string{"f32", "u32", "i32"} {
			module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: fmt.Sprintf(`
@vertex
fn corner(@location(0) value: vec4<%s>) -> @builtin(position) vec4f {
	return vec4f(f32(value.x));
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1);
}
`, scalar)})
			if err != nil {
				t.Errorf("CreateShaderModule answered %v for a %s input", err, scalar)
				return
			}
			modules = append(modules, module)
		}
		for format := gfx.VertexFormatUint8x2; format <= gfx.VertexFormatUnorm1010102; format++ {
			buffers := []gfx.VertexBufferLayout{{ArrayStride: 16, Attributes: []gfx.VertexAttribute{{Format: format}}}}
			created := false
			for _, module := range modules {
				pipeline, err := device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
					Vertex: gfx.VertexState{Module: module, Buffers: buffers},
					Fragment: gfx.FragmentState{Module: module, Targets: []gfx.ColorTargetState{{
						Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
					}}},
				})
				if errors.Is(err, gfx.ErrVertexMismatch) {
					continue
				}
				if err != nil {
					t.Errorf("CreateRenderPipeline answered %v for the vertex format %d", err, format)
				} else {
					device.ReleaseRenderPipeline(pipeline)
				}
				created = true
				break
			}
			if !created {
				t.Errorf("gfx fed no input of f32, u32 nor i32 with the vertex format %d", format)
			}
		}
	})
}

func TestEachPrimitiveDepthStencilMultisampleAndBlendStateCreatesAPipeline(t *testing.T) {
	stencilFace := gfx.StencilFaceState{
		Compare: gfx.CompareFunctionEqual, FailOp: gfx.StencilOperationZero,
		DepthFailOp: gfx.StencilOperationInvert, PassOp: gfx.StencilOperationIncrementWrap,
	}
	alphaBlending := gfx.BlendComponent{SrcFactor: gfx.BlendFactorSrcAlpha, DstFactor: gfx.BlendFactorOneMinusSrcAlpha, Operation: gfx.BlendOperationAdd}
	adjustments := map[string]func(descriptor *gfx.RenderPipelineDescriptor){
		"point list": func(d *gfx.RenderPipelineDescriptor) { d.Primitive.Topology = gfx.PrimitiveTopologyPointList },
		"line list":  func(d *gfx.RenderPipelineDescriptor) { d.Primitive.Topology = gfx.PrimitiveTopologyLineList },
		"line strip": func(d *gfx.RenderPipelineDescriptor) { d.Primitive.Topology = gfx.PrimitiveTopologyLineStrip },
		"indexed strip": func(d *gfx.RenderPipelineDescriptor) {
			d.Primitive = gfx.PrimitiveState{Topology: gfx.PrimitiveTopologyTriangleStrip, StripIndexFormat: gfx.IndexFormatUint16}
		},
		"clockwise culling the back": func(d *gfx.RenderPipelineDescriptor) {
			d.Primitive.FrontFace, d.Primitive.CullMode = gfx.FrontFaceCW, gfx.CullModeBack
		},
		"culling the front": func(d *gfx.RenderPipelineDescriptor) { d.Primitive.CullMode = gfx.CullModeFront },
		"depth tested and written": func(d *gfx.RenderPipelineDescriptor) {
			d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatDepth24Plus, DepthWriteEnabled: true, DepthCompare: gfx.CompareFunctionLess}
		},
		"stencil tested on both faces": func(d *gfx.RenderPipelineDescriptor) {
			d.DepthStencil = gfx.DepthStencilState{
				Format: gfx.TextureFormatDepth24PlusStencil8, DepthCompare: gfx.CompareFunctionAlways,
				StencilFront: stencilFace, StencilBack: stencilFace, StencilReadMask: 0xFF, StencilWriteMask: 0xFF,
				DepthBias: 1, DepthBiasSlopeScale: 0.5,
			}
		},
		"stencil alone, its faces zero": func(d *gfx.RenderPipelineDescriptor) {
			d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatStencil8}
		},
		"four samples, every one by a zero mask": func(d *gfx.RenderPipelineDescriptor) {
			d.Multisample = gfx.MultisampleState{Count: 4, AlphaToCoverageEnabled: true}
		},
		"blended, alpha's component zero": func(d *gfx.RenderPipelineDescriptor) {
			d.Fragment.Targets[0].Blend = gfx.BlendState{Color: alphaBlending}
		},
		"blended by a constant into the red channel": func(d *gfx.RenderPipelineDescriptor) {
			constant := gfx.BlendComponent{SrcFactor: gfx.BlendFactorConstant, DstFactor: gfx.BlendFactorOneMinusConstant, Operation: gfx.BlendOperationReverseSubtract}
			d.Fragment.Targets[0].Blend = gfx.BlendState{Color: constant, Alpha: alphaBlending}
			d.Fragment.Targets[0].WriteMask = gfx.ColorWriteFlagRed
		},
		"no fragment stage": func(d *gfx.RenderPipelineDescriptor) {
			d.Fragment = gfx.FragmentState{}
			d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatDepth32Float, DepthWriteEnabled: true, DepthCompare: gfx.CompareFunctionLessEqual}
		},
	}
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		for name, adjust := range adjustments {
			createRenderPipeline(t, device, triangleWGSL, nil, nil, adjust)
			if logged := h.takeLogged(); len(logged) != 0 {
				t.Errorf("%s: logged %v", name, logged)
			}
		}
	})
}

func TestAComputePipelinesConstantsReachTheModulesOverrides(t *testing.T) {
	const overridingWGSL = `
override scale: f32 = 1;
@group(0) @binding(0) var<storage, read_write> scaled: f32;

@compute @workgroup_size(1)
fn main() {
	scaled = scale;
}
`
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	var module gfx.ShaderModule
	h.readDevice(func(device gfx.Device) {
		var err error
		if module, err = device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: overridingWGSL}); err != nil {
			t.Fatalf("CreateShaderModule answered %v", err)
		}
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, Constants: map[string]float64{"scale": 2}}); err != nil {
			t.Errorf("CreateComputePipeline answered %v for the module's override", err)
		}
	})
	if logged := h.takeLogged(); len(logged) != 0 {
		t.Errorf("a constant the module overrides logged %v", logged)
	}
	h.readDevice(func(device gfx.Device) {
		if _, err := device.CreateComputePipeline(gfx.ComputePipelineDescriptor{Module: module, Constants: map[string]float64{"absent": 2}}); err != nil {
			t.Errorf("CreateComputePipeline answered %v, want the validation error logged", err)
		}
	})
	if logged := h.takeLogged(); len(logged) != 1 {
		t.Errorf("a constant the module does not override logged %v, want one error", logged)
	}
}

// TestADescriptorWgpuNativeAbortsOnAnswersAnErrorInstead asks for each
// object wgpu-native would abort the process on.
func TestADescriptorWgpuNativeAbortsOnAnswersAnErrorInstead(t *testing.T) {
	h := newHarness(t)
	h.mustSpawn(nil, nil)

	h.readDevice(func(device gfx.Device) {
		layout := func(entry gfx.BindGroupLayoutEntry) error {
			entry.Visibility |= gfx.ShaderStageFlagCompute
			_, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{entry}})
			return err
		}
		pipeline := func(adjust func(descriptor *gfx.RenderPipelineDescriptor)) error {
			module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: triangleWGSL})
			if err != nil {
				return fmt.Errorf("creating the module: %w", err)
			}
			defer device.ReleaseShaderModule(module)
			descriptor := gfx.RenderPipelineDescriptor{
				Vertex: gfx.VertexState{Module: module},
				Fragment: gfx.FragmentState{Module: module, Targets: []gfx.ColorTargetState{{
					Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
				}}},
			}
			adjust(&descriptor)
			_, err = device.CreateRenderPipeline(descriptor)
			return err
		}
		uniform, err := device.CreateBindGroupLayout(gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{{
			Binding: 0, Visibility: gfx.ShaderStageFlagCompute, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform},
		}}})
		if err != nil {
			t.Errorf("CreateBindGroupLayout answered %v", err)
		}
		for name, err := range map[string]error{
			"a layout entry binding nothing":                 layout(gfx.BindGroupLayoutEntry{}),
			"a layout entry of a buffer type naming none":    layout(gfx.BindGroupLayoutEntry{Buffer: gfx.BufferBindingLayout{Type: 9}}),
			"a layout entry of a sampler type naming none":   layout(gfx.BindGroupLayoutEntry{Sampler: gfx.SamplerBindingLayout{Type: 9}}),
			"a layout entry of a sample type naming none":    layout(gfx.BindGroupLayoutEntry{Texture: gfx.TextureBindingLayout{SampleType: 9}}),
			"a layout entry of a view dimension naming none": layout(gfx.BindGroupLayoutEntry{Texture: gfx.TextureBindingLayout{SampleType: gfx.TextureSampleTypeFloat, ViewDimension: 9}}),
			"a storage texture of no format":                 layout(gfx.BindGroupLayoutEntry{StorageTexture: gfx.StorageTextureBindingLayout{Access: gfx.StorageTextureAccessWriteOnly}}),
			"a layout entry visible to a stage naming none":  layout(gfx.BindGroupLayoutEntry{Visibility: 0x8, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform}}),
			"a minimum binding size of math.MaxUint64":       layout(gfx.BindGroupLayoutEntry{Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: ^uint64(0)}}),
			"a bind group entry binding nothing": func() error {
				_, err := device.CreateBindGroup(gfx.BindGroupDescriptor{Layout: uniform, Entries: []gfx.BindGroupEntry{{Binding: 0}}})
				return err
			}(),
			"a vertex format naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.Vertex.Buffers = []gfx.VertexBufferLayout{{ArrayStride: 16, Attributes: []gfx.VertexAttribute{{Format: 99, ShaderLocation: 3}}}}
			}),
			"a step mode naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.Vertex.Buffers = []gfx.VertexBufferLayout{{ArrayStride: 16, StepMode: 9}}
			}),
			"a topology naming none":   pipeline(func(d *gfx.RenderPipelineDescriptor) { d.Primitive.Topology = 9 }),
			"a front face naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) { d.Primitive.FrontFace = 9 }),
			"a cull mode naming none":  pipeline(func(d *gfx.RenderPipelineDescriptor) { d.Primitive.CullMode = 9 }),
			"a depth-stencil format naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.DepthStencil = gfx.DepthStencilState{Format: 999}
			}),
			"a depth write to Stencil8": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatStencil8, DepthWriteEnabled: true}
			}),
			"a depth compare naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatDepth32Float, DepthCompare: 99}
			}),
			"a stencil operation naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.DepthStencil = gfx.DepthStencilState{Format: gfx.TextureFormatStencil8, StencilBack: gfx.StencilFaceState{PassOp: 99}}
			}),
			"a blend factor naming none": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.Fragment.Targets[0].Blend.Color.SrcFactor = 99
			}),
			"a write mask beyond the four channels": pipeline(func(d *gfx.RenderPipelineDescriptor) {
				d.Fragment.Targets[0].WriteMask = 0x10
			}),
		} {
			if err == nil {
				t.Errorf("%s answered no error", name)
			}
		}
	})
}

// sampledLayout lays out a group of a uniform buffer, a float texture and a
// filtering sampler.
var sampledLayout = gfx.BindGroupLayoutDescriptor{Entries: []gfx.BindGroupLayoutEntry{
	{Binding: 0, Visibility: gfx.ShaderStageFlagFragment, Buffer: gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform}},
	{Binding: 1, Visibility: gfx.ShaderStageFlagFragment, Texture: gfx.TextureBindingLayout{
		SampleType: gfx.TextureSampleTypeFloat, ViewDimension: gfx.TextureViewDimension2D,
	}},
	{Binding: 2, Visibility: gfx.ShaderStageFlagFragment, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}},
}}

// createSampledResources creates the buffer, texture view and sampler
// sampledLayout lays out, and answers their bind group entries and the
// function releasing them.
func createSampledResources(t *testing.T, device gfx.Device) ([]gfx.BindGroupEntry, func()) {
	buffer := createBuffer(t, device, 16, gfx.BufferUsageFlagUniform)
	texture := createTexture(t, device, 4)
	view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v", err)
	}
	sampler, err := device.CreateSampler(gfx.SamplerDescriptor{})
	if err != nil {
		t.Errorf("CreateSampler answered %v", err)
	}
	entries := []gfx.BindGroupEntry{{Binding: 0, Buffer: buffer}, {Binding: 1, TextureView: view}, {Binding: 2, Sampler: sampler}}
	return entries, func() {
		device.ReleaseSampler(sampler)
		device.ReleaseTextureView(view)
		device.ReleaseTexture(texture)
		device.ReleaseBuffer(buffer)
	}
}

// createBuffer creates a buffer of size bytes for usage.
func createBuffer(t *testing.T, device gfx.Device, size uint64, usage gfx.BufferUsageFlags) gfx.Buffer {
	buffer, err := device.CreateBuffer(gfx.BufferDescriptor{Size: size, Usage: usage})
	if err != nil {
		t.Errorf("CreateBuffer answered %v", err)
	}
	return buffer
}

// createView creates a 1x1 texture of format for usage, and answers its
// view.
func createView(t *testing.T, device gfx.Device, format gfx.TextureFormat, usage gfx.TextureUsageFlags) gfx.TextureView {
	texture, err := device.CreateTexture(gfx.TextureDescriptor{Size: gfx.Extent3D{Width: 1, Height: 1, DepthOrArrayLayers: 1}, Format: format, Usage: usage})
	if err != nil {
		t.Errorf("CreateTexture answered %v for %v", err, format)
	}
	view, err := device.CreateTextureView(texture, gfx.TextureViewDescriptor{})
	if err != nil {
		t.Errorf("CreateTextureView answered %v for %v", err, format)
	}
	return view
}

// createRenderPipeline creates a pipeline of wgsl's corner and paint, over a
// layout of groups, or the zero layout, reflected, when groups is nil,
// drawing triangles from buffers to an RGBA8Unorm target, its descriptor
// adjusted by adjust unless nil.
func createRenderPipeline(t *testing.T, device gfx.Device, wgsl string, groups []gfx.BindGroupLayout, buffers []gfx.VertexBufferLayout, adjust func(descriptor *gfx.RenderPipelineDescriptor)) gfx.RenderPipeline {
	module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{WGSL: wgsl})
	if err != nil {
		t.Errorf("CreateShaderModule answered %v", err)
	}
	defer device.ReleaseShaderModule(module)
	var layout gfx.PipelineLayout
	if groups != nil {
		if layout, err = device.CreatePipelineLayout(gfx.PipelineLayoutDescriptor{BindGroupLayouts: groups}); err != nil {
			t.Errorf("CreatePipelineLayout answered %v", err)
		}
		defer device.ReleasePipelineLayout(layout)
	}
	descriptor := gfx.RenderPipelineDescriptor{
		Layout: layout,
		Vertex: gfx.VertexState{Module: module, EntryPoint: "corner", Buffers: buffers},
		Fragment: gfx.FragmentState{Module: module, EntryPoint: "paint", Targets: []gfx.ColorTargetState{{
			Format: gfx.TextureFormatRGBA8Unorm, WriteMask: gfx.ColorWriteFlagAll,
		}}},
	}
	if adjust != nil {
		adjust(&descriptor)
	}
	pipeline, err := device.CreateRenderPipeline(descriptor)
	if err != nil {
		t.Errorf("CreateRenderPipeline answered %v", err)
	}
	return pipeline
}

// triangleWGSL draws a triangle of one color.
const triangleWGSL = `
@vertex
fn corner(@builtin(vertex_index) index: u32) -> @builtin(position) vec4f {
	let corners = array(vec2f(0, 0.8), vec2f(-0.8, -0.8), vec2f(0.8, -0.8));
	return vec4f(corners[index], 0, 1);
}

@fragment
fn paint() -> @location(0) vec4f {
	return vec4f(1, 0.5, 0, 1);
}
`

// squaresWGSL writes the square of each invocation's index into binding 0.
const squaresWGSL = `
@group(0) @binding(0) var<storage, read_write> squares: array<u32>;

@compute @workgroup_size(4)
fn square(@builtin(global_invocation_id) id: vec3u) {
	squares[id.x] = id.x * id.x;
}
`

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
