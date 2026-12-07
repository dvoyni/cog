package rendertest_test

import (
	"strings"
	"testing"

	"github.com/dvoyni/cog/plugins/render"
	"github.com/dvoyni/cog/plugins/render/rendertest"
)

// The layout tests' shader, layout.wgsl: a uniform block scene, of an
// array<Light, 4> and a u32; a texture albedo; and a storage buffer rows, a
// runtime-sized array<Row>, each Row a mat3x2<f32>, a u32 and an Argument of
// a vec4<f32> and an f32.
const layoutWGSL = `struct Light { position: vec3f, range: f32 }
struct Scene { lights: array<Light, 4>, count: u32 }
struct Argument { tint: vec4f, strength: f32 }
struct Row { transform: mat3x2f, layer: u32, argument: Argument }
@group(1) @binding(0) var<uniform> scene: Scene;
@group(1) @binding(1) var albedo: texture_2d<f32>;
@group(2) @binding(0) var<storage, read> rows: array<Row>;
@vertex fn vertex_main(@location(0) position: vec3f, @builtin(instance_index) instance: u32) -> @builtin(position) vec4f {
	let row = rows[instance];
	return vec4f(row.transform * position, f32(row.layer), 1.0) * row.argument.strength + row.argument.tint;
}
@fragment fn fragment_main() -> @location(0) vec4f {
	let light = scene.lights[0];
	return textureLoad(albedo, vec2i(0), 0) * f32(scene.count) + vec4f(light.position, light.range);
}
`

// rowArgument mirrors layout.wgsl's Argument: a vec4<f32> and an f32, padded
// to its 32 bytes.
type rowArgument struct {
	Tint     [4]float32
	Strength float32
	_        [12]byte
}

// unpaddedArgument is rowArgument without its padding, of 20 bytes.
type unpaddedArgument struct {
	Tint     [4]float32
	Strength float32
}

// sceneLight mirrors layout.wgsl's Light: a vec3<f32> and an f32.
type sceneLight struct {
	Position [3]float32
	Range    float32
}

// swappedLight is sceneLight with its fields swapped, of its size but not
// its member offsets.
type swappedLight struct {
	Range    float32
	Position [3]float32
}

// sceneBlock mirrors layout.wgsl's uniform block scene: four lights and a
// count, padded to its 80 bytes.
type sceneBlock struct {
	Lights [4]sceneLight
	Count  uint32
	_      [12]byte
}

func TestAGoTypeIsCheckedAgainstTheTypeAtAPathWithinABinding(t *testing.T) {
	// Each check is given layout.wgsl's shader and one of a missing file,
	// and answers an error naming each of its wanted parts, or none for
	// none.
	checks := []struct {
		name      string
		check     func(inventory render.Inventory, shader, missing render.Shader) error
		wantParts []string
	}{
		{name: "an element's member of a runtime-sized array", check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](shader, "rows", "[].argument")
		}},
		{name: "an element of a fixed array within a uniform block", check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[sceneLight](shader, "scene", "lights[]")
		}},
		{name: "a uniform block whole", check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[sceneBlock](shader, "scene", "")
		}},
		{name: "a type of another size", wantParts: []string{"rows", `"[].argument"`, "unpaddedArgument", "20 bytes", "32"}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[unpaddedArgument](shader, "rows", "[].argument")
		}},
		{name: "a type of other offsets", wantParts: []string{"scene", `"lights[]"`, "swappedLight", "Position", "offset 4", "range", "12"}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[swappedLight](shader, "scene", "lights[]")
		}},
		{name: "a member the type lacks", wantParts: []string{"rows", `colour, which is no member of the type at "[]"`}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](shader, "rows", "[].colour")
		}},
		{name: "an element of no array", wantParts: []string{"rows", `the type at "[].argument", which is no array`}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](shader, "rows", "[].argument[]")
		}},
		{name: "a binding the shader lacks", wantParts: []string{"missing"}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](shader, "missing", "")
		}},
		{name: "a binding of no buffer", wantParts: []string{"albedo", "texture"}, check: func(inventory render.Inventory, shader, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](shader, "albedo", "")
		}},
		{name: "a shader that failed", wantParts: []string{"failed"}, check: func(inventory render.Inventory, _, missing render.Shader) error {
			return inventory.CheckLayout[rowArgument](missing, "rows", "[].argument")
		}},
		{name: "a shader render does not hold", wantParts: []string{"does not hold"}, check: func(inventory render.Inventory, _, _ render.Shader) error {
			return inventory.CheckLayout[rowArgument](render.Shader{}, "rows", "[].argument")
		}},
	}
	h := rendertest.NewHarness(t)
	h.ExpectReport(render.ReportKindLoadFailed)
	answers := make([]error, len(checks))
	spawnShaderHarness(t, h, nil, map[string]string{"layout.wgsl": layoutWGSL}, 1, func(frameIndex int, inventory render.Inventory, frame render.Frame) {
		shader := inventory.AcquireShader("layout.wgsl")
		missing := inventory.AcquireShader("missing.wgsl")
		for index, check := range checks {
			answers[index] = check.check(inventory, shader, missing)
		}
	})

	for index, check := range checks {
		err := answers[index]
		if check.wantParts == nil {
			if err != nil {
				t.Errorf("%s: answered %v, want it to fit", check.name, err)
			}
			continue
		}
		if err == nil {
			t.Errorf("%s: answered no error, want one naming %q", check.name, check.wantParts)
			continue
		}
		for _, part := range check.wantParts {
			if !strings.Contains(err.Error(), part) {
				t.Errorf("%s: answered %q, want it to name %q", check.name, err, part)
			}
		}
	}
}
