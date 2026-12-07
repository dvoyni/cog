package rendertest_test

import (
	"errors"
	"fmt"
	"reflect"
	"strings"
	"testing"
	"testing/fstest"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/wgsl/reflection"
	"github.com/dvoyni/cog/plugins/gfx"
	"github.com/dvoyni/cog/plugins/gfx/recording"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// litWGSL is a shader reading a camera's uniform block, whose variant with
// SKINNED reads a runtime-sized array of joints and a second vertex input.
const litWGSL = `struct Camera { view: mat4x4f, time: f32 }
@group(0) @binding(0) var<uniform> camera: Camera;
#if SKINNED
@group(2) @binding(1) var<storage, read> joints: array<mat4x4f>;
@vertex fn vertex_main(@location(0) position: vec3f, @location(1) weights: vec4u) -> @builtin(position) vec4f {
	return joints[weights.x] * camera.view * vec4f(position, 1.0);
}
#else
@vertex fn vertex_main(@location(0) position: vec3f) -> @builtin(position) vec4f {
	return camera.view * vec4f(position, 1.0);
}
#endif
@fragment fn fragment_main() -> @location(0) vec4f {
	return vec4f(camera.time);
}
`

// cameraBinding is litWGSL's camera block; litBindings are the bindings of
// litWGSL with no defines, and skinnedBindings those of its variant with
// SKINNED.
var (
	cameraBinding = gfx.ShaderBinding{
		Name:        "camera",
		Buffer:      gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeUniform, MinBindingSize: 80},
		Type:        gfx.ShaderType{Size: 80, Members: []gfx.ShaderStructMember{{Name: "view", Type: gfx.ShaderType{Size: 64}}, {Name: "time", Offset: 64, Type: gfx.ShaderType{Size: 4}}}},
		EntryPoints: []string{"vertex_main", "fragment_main"},
	}
	litBindings     = []gfx.ShaderBinding{cameraBinding}
	skinnedBindings = []gfx.ShaderBinding{cameraBinding, {
		Name:        "joints",
		Group:       2,
		Binding:     1,
		Buffer:      gfx.BufferBindingLayout{Type: gfx.BufferBindingTypeReadOnlyStorage, MinBindingSize: 64},
		Type:        gfx.ShaderType{Size: 64, Element: &gfx.ShaderType{Size: 64}, ElementStride: 64},
		EntryPoints: []string{"vertex_main"},
	}}
)

func TestAShadersReflectionIsWhatTheRecordingAdapterReflectsOfItsWGSLPreprocessedWithItsDefines(t *testing.T) {
	tests := []struct {
		name         string
		defines      []gfx.ShaderDefine
		entryPoint   string
		wantBindings []gfx.ShaderBinding
		// wantPipelineError is what the error of a pipeline feeding
		// location 0 alone holds, empty for none.
		wantPipelineError string
	}{
		{name: "no defines", wantBindings: litBindings},
		{name: "no defines, the entry point named", entryPoint: "vertex_main", wantBindings: litBindings},
		{name: "SKINNED", defines: []gfx.ShaderDefine{{Name: "SKINNED"}}, wantBindings: skinnedBindings, wantPipelineError: "location 1 feeds the shader's input vec4<u32>"},
		{name: "an entry point the shader lacks", entryPoint: "vertex_skinned", wantBindings: litBindings, wantPipelineError: `no vertex entry point "vertex_skinned"`},
	}
	wantEntryPoints := []gfx.ShaderEntryPoint{{Name: "vertex_main", Stage: gfx.ShaderStageFlagVertex}, {Name: "fragment_main", Stage: gfx.ShaderStageFlagFragment}}
	h := rendertest.NewHarness(t)
	bindings := make([][]gfx.ShaderBinding, len(tests))
	entryPoints := make([][]gfx.ShaderEntryPoint, len(tests))
	pipelineErrors := make([]error, len(tests))
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: func(_ *kernel.Kernel, deviceHandle kernel.Read[gfx.Device]) {
		device := deviceHandle.Get()
		for index, test := range tests {
			module := compileShader(t, device, test.defines)
			var err error
			if bindings[index], err = device.ShaderModuleBindings(module); err != nil {
				t.Errorf("%s: %v", test.name, err)
			}
			if entryPoints[index], err = device.ShaderModuleEntryPoints(module); err != nil {
				t.Errorf("%s: %v", test.name, err)
			}
			_, pipelineErrors[index] = createPipeline(device, module, test.entryPoint)
		}
	}})

	h.Step()

	for index, test := range tests {
		if !reflect.DeepEqual(bindings[index], test.wantBindings) {
			t.Errorf("%s: the reflection answered bindings\n%+v\nwant\n%+v", test.name, bindings[index], test.wantBindings)
		}
		if !reflect.DeepEqual(entryPoints[index], wantEntryPoints) {
			t.Errorf("%s: the reflection answered entry points %+v, want %+v", test.name, entryPoints[index], wantEntryPoints)
		}
		if test.wantPipelineError == "" && pipelineErrors[index] != nil || test.wantPipelineError != "" && (pipelineErrors[index] == nil || !strings.Contains(pipelineErrors[index].Error(), test.wantPipelineError)) {
			t.Errorf("%s: a pipeline feeding location 0 alone answered %v, want an error holding %q, empty for none", test.name, pipelineErrors[index], test.wantPipelineError)
		}
	}
}

func TestAReflectionAnswerQueuedWithAnswerNextWinsOverTheRecordingAdaptersOnce(t *testing.T) {
	queuedBindings := []gfx.ShaderBinding{{Name: "queued", Group: 0, Binding: 3, Sampler: gfx.SamplerBindingLayout{Type: gfx.SamplerBindingTypeFiltering}}}
	h := rendertest.NewHarness(t)
	h.AnswerNext(recording.CallKindReflectBindings, recording.Answer{Bindings: queuedBindings})
	h.AnswerNext(recording.CallKindReflectVertexInputs, recording.Answer{VertexInputs: []gfx.VertexInput{{Location: 3, Type: gfx.ScalarTypeUint32, Components: 1}}})
	var bindings [2][]gfx.ShaderBinding
	var pipelineErrors [2]error
	h.Spawn(nil, &firstFramePlugin[kernel.Read[gfx.Device]]{onFirstFrame: func(_ *kernel.Kernel, deviceHandle kernel.Read[gfx.Device]) {
		device := deviceHandle.Get()
		module := compileShader(t, device, nil)
		for index := range 2 {
			bindings[index], _ = device.ShaderModuleBindings(module)
			_, pipelineErrors[index] = createPipeline(device, module, "")
		}
	}})

	h.Step()

	if want := [2][]gfx.ShaderBinding{queuedBindings, litBindings}; fmt.Sprint(bindings) != fmt.Sprint(want) {
		t.Errorf("two reflections of a module's bindings answered\n%+v\nwant\n%+v\nthe answer queued, then the reflection's", bindings, want)
	}
	if !errors.Is(pipelineErrors[0], gfx.ErrVertexMismatch) || !strings.Contains(pipelineErrors[0].Error(), "location 3") || pipelineErrors[1] != nil {
		t.Errorf("two pipelines feeding location 0 alone answered %v, want an error naming location 3, which the inputs queued read, then none", pipelineErrors)
	}
}

func TestAShaderThatDoesNotCompileFailsTheTestWithNagasErrorNamingTheShader(t *testing.T) {
	const brokenWGSL = "@vertex fn vertex_main( {\n"
	_, nagaErr := reflection.Reflect(brokenWGSL)
	if nagaErr == nil {
		t.Fatal("naga compiled the broken shader")
	}
	fake := &fakeTest{TB: t}
	h := rendertest.NewHarness(fake)
	h.Spawn(nil, &loaderPlugin{
		files: fstest.MapFS{"broken.wgsl": {Data: []byte(brokenWGSL)}},
		duringFrame: func(frameIndex int, inventory render.Inventory, _ render.Frame) {
			if frameIndex == 0 {
				inventory.AcquireShader("broken.wgsl")
			}
		},
	})
	h.OpenWindow(platform.Size{Width: 64, Height: 48})

	h.Step()

	if failures := fake.takeFailures(); len(failures) != 1 || !strings.Contains(failures[0], `shader "broken.wgsl"`) || !strings.Contains(failures[0], nagaErr.Error()) {
		t.Errorf("the harness failed the test with %q, want one failure naming broken.wgsl and holding naga's error %q", failures, nagaErr)
	}
}

// compileShader preprocesses litWGSL, as lit.wgsl, with defines and makes
// its module, failing t on an error.
func compileShader(t *testing.T, device gfx.Device, defines []gfx.ShaderDefine) gfx.ShaderModule {
	text, err := device.PreprocessShader(fstest.MapFS{"lit.wgsl": {Data: []byte(litWGSL)}}, "lit.wgsl", defines)
	if err != nil {
		t.Error(err)
	}
	module, err := device.CreateShaderModule(gfx.ShaderModuleDescriptor{Label: "lit.wgsl", WGSL: text})
	if err != nil {
		t.Error(err)
	}
	return module
}

// createPipeline makes a render pipeline of module's vertex entry point
// named entryPoint, an empty name its only one, its buffers feeding location
// 0 alone, with a vec3<f32>, and its fragment entry point drawing into no
// target.
func createPipeline(device gfx.Device, module gfx.ShaderModule, entryPoint string) (gfx.RenderPipeline, error) {
	buffers := []gfx.VertexBufferLayout{{ArrayStride: 12, Attributes: []gfx.VertexAttribute{{Format: gfx.VertexFormatFloat32x3, ShaderLocation: 0}}}}
	return device.CreateRenderPipeline(gfx.RenderPipelineDescriptor{
		Vertex:      gfx.VertexState{Module: module, EntryPoint: entryPoint, Buffers: buffers},
		Multisample: gfx.MultisampleState{Count: 1, Mask: ^uint64(0)},
		Fragment:    gfx.FragmentState{Module: module, EntryPoint: "fragment_main"},
	})
}
