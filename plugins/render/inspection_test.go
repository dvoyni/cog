package render

import (
	"errors"
	"fmt"
	"math"
	"strings"
	"testing"
	"time"

	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render/internal/handle"
)

// makeTestHandle answers the handle of kind H in slot index, generation 1,
// as render's labels name it.
func makeTestHandle[H handle.Handle](t *testing.T, kind string, index int) H {
	t.Helper()
	h, ok := handle.ParseLabel[H](fmt.Sprintf("render %s %d.1: test", kind, index))
	if !ok {
		t.Fatalf("no %s handle %d", kind, index)
	}
	return h
}

func TestAnInspectionsStringWritesItsBeatListsLoadsAndWritesPipelinesAndBindGroupsReportsAndTimingsInOrderEqualLinesInARowCounted(t *testing.T) {
	texture := func(index int) Texture { return makeTestHandle[Texture](t, "texture", index) }
	buffer := func(index int) Buffer { return makeTestHandle[Buffer](t, "buffer", index) }
	shader := func(index int) Shader { return makeTestHandle[Shader](t, "shader", index) }
	material := func(index int) Material { return makeTestHandle[Material](t, "material", index) }
	litState := State{CullMode: CullModeBack, Depth: DepthState{Compare: CompareFunctionLess, Write: true}}
	litState.ColorTargets[0].Blend.Color = BlendComponent{SourceFactor: BlendFactorSourceAlpha, DestinationFactor: BlendFactorOneMinusSourceAlpha}
	lit := InspectedMaterial{
		Material: material(1), Shader: shader(1), VertexEntryPoint: "vertex_main", FragmentEntryPoint: "fragment_main", State: litState,
		Parameters: []InspectedParameter{
			{Name: "albedo", Group: 1, Binding: 0, TextureView: TextureView{Texture: texture(3), MipLevelCount: 1, LayerCount: 1, Dimension: TextureViewDimension2D, Aspect: TextureAspectAll}},
			{Name: "albedo_sampler", Group: 1, Binding: 1, Sampler: SamplerDescriptor{MagFilter: FilterModeLinear}},
		},
	}
	camera := []InspectedParameter{{Name: "camera", Group: 0, Binding: 0, Uniform: []byte{0, 0, 0x80, 0x3f, 0, 0, 0, 0}}}
	equalDraw := InspectedDraw{
		Material: lit, PassParameters: camera, IndexCount: 6, InstanceCount: 1,
		DrawParameters: []InspectedParameter{{Name: "object", Group: 2, Binding: 0, Uniform: []byte{1, 0, 0, 0}}},
	}
	inspection := Inspection{
		Beat: metronome.Beat{Tick: 42, InterpolatedTick: 40},
		CommandLists: []InspectedCommandList{{
			Label: "scene",
			Passes: []InspectedPass{{
				Position:     0,
				Label:        "main",
				ColorTargets: []ColorTarget{{Texture: texture(1), Clear: true, ClearColor: Color{A: 1}}},
				DepthStencil: DepthStencilTarget{Texture: texture(2), Clear: true, ClearDepth: 1},
				Draws: []InspectedDraw{
					equalDraw, equalDraw, equalDraw,
					{
						Material: lit, PassParameters: camera, IndexCount: 6, InstanceCount: 2, FirstInstance: 1,
						InstanceBuffers: []BufferRange{{Buffer: buffer(1), Offset: 16}},
						DrawParameters:  []InspectedParameter{{Name: "object", Group: 2, Binding: 0, Uniform: []byte{2, 0, 0, 0}}},
					},
					{
						Material:       InspectedMaterial{Material: material(2), Shader: shader(2), VertexEntryPoint: "vertex_main", Parameters: []InspectedParameter{{Name: "mask", Group: 1, Binding: 0, Default: true}}},
						PassParameters: camera, VertexCount: 3, InstanceCount: 1,
					},
				},
			}},
			ComputePasses: []InspectedComputePass{{
				Position: 1,
				Label:    "cull",
				Dispatches: []InspectedDispatch{{
					Shader: shader(3), EntryPoint: "cull", X: 4, Y: 1, Z: 1,
					Parameters: []InspectedParameter{{Name: "objects", Group: 0, Binding: 0, Buffer: BufferRange{Buffer: buffer(2), Size: 32}}},
				}},
			}},
			Copies: []InspectedCopy{
				{Position: 2, SourceBuffer: BufferRange{Buffer: buffer(2), Offset: 4, Size: 8}, DestinationBuffer: BufferRange{Buffer: buffer(3), Size: 8}},
				{Position: 3, DestinationBuffer: BufferRange{Buffer: buffer(3), Offset: 8, Size: 8}},
				{Position: 4, SourceTexture: texture(3), SourceRegion: TextureRegion{Width: 2, Height: 2}, DestinationTexture: texture(1), DestinationRegion: TextureRegion{X: 4, Y: 4, Width: 2, Height: 2}},
			},
			Readbacks: []InspectedReadback{{Position: 5, SourceBuffer: BufferRange{Buffer: buffer(2), Size: 8}}},
		}},
		MadeAssets:         []InspectedAsset{{Texture: texture(3), Label: "mask.png"}, {Buffer: buffer(2), Label: "objects"}, {Shader: shader(3), Label: "cull.wgsl"}},
		Writes:             []InspectedWrite{{Buffer: BufferRange{Buffer: buffer(2), Size: 32}}, {Texture: texture(3), Region: TextureRegion{X: 1, Y: 2, Width: 2, Height: 1}, LayerCount: 1}},
		TemporaryTextures:  []Texture{texture(4)},
		TemporaryBuffers:   []BufferRange{{Buffer: buffer(4), Size: 16}},
		TemporaryMeshes:    []Mesh{makeTestHandle[Mesh](t, "mesh", 1)},
		VersionedMaterials: []Material{material(1)},
		MadePipelines:      []InspectedPipeline{{Shader: shader(1), VertexEntryPoint: "vertex_main", FragmentEntryPoint: "fragment_main", State: litState}, {Shader: shader(3), ComputeEntryPoint: "cull"}},
		MadeBindGroups:     []InspectedBindGroup{{Kind: BindGroupKindParameters}, {Kind: BindGroupKindParameters}, {Kind: BindGroupKindMaterial}, {Kind: BindGroupKindDefault}},
		Reports:            []Report{{Kind: ReportKindCopyRefused, Err: errors.New("render: a copy refused")}},
		PassTimings:        []PassTiming{{Order: 5, Label: "main", Duration: 3 * time.Microsecond}, {Order: math.MinInt32, Label: "render: mips", Duration: time.Microsecond}},
	}

	litDescription := "shader 1.1, vertex vertex_main, fragment fragment_main · target 0 blends colour source-alpha, one-minus-source-alpha, add and alpha one, zero, add · depth test less · depth written · cull back"
	want := strings.Join([]string{
		"frame 42, interpolated tick 40",
		"",
		`  list 1 "scene"`,
		`    pass "main" → texture 1.1, cleared to (0, 0, 0, 1) · depth-stencil texture 2.1, cleared to depth 1 and stencil 0`,
		"      pass parameter @group(0) @binding(0) camera = uniform 0000803f 00000000",
		"      material 1.1 of " + litDescription,
		"        parameter @group(1) @binding(0) albedo = texture 3.1 as 2d, mip 0, layer 0, aspect all",
		"        parameter @group(1) @binding(1) albedo_sampler = sampler, mag filter linear",
		"        draw index count 6, instance count 1 · @group(2) @binding(0) object = uniform 01000000 ×3",
		"        draw index count 6, instance count 2, first instance 1 · instance buffers buffer 1.1 at 16 · @group(2) @binding(0) object = uniform 02000000",
		"      material 2.1 of shader 2.1, vertex vertex_main, no fragment stage · default state",
		"        parameter @group(1) @binding(0) mask = default",
		"        draw vertex count 3, instance count 1",
		`    compute pass "cull"`,
		"      dispatch 4×1×1 of shader 3.1, compute cull · @group(0) @binding(0) objects = buffer 2.1, 32 bytes at 0",
		"    copy buffer 2.1, 8 bytes at 4 → buffer 3.1, 8 bytes at 0",
		"    clear buffer 3.1, 8 bytes at 8",
		"    copy texture 3.1 mip 0 layer 0, 2×2 at (0,0) → texture 1.1 mip 0 layer 0, 2×2 at (4,4)",
		"    readback buffer 2.1, 8 bytes at 0",
		"",
		`  made texture 3.1 "mask.png"`,
		`  made buffer 2.1 "objects"`,
		`  made shader 3.1 "cull.wgsl"`,
		"  wrote buffer 2.1, 32 bytes at 0",
		"  wrote texture 3.1 mip 0 layer 0, 2×1 at (1,2)",
		"  took temporary texture 4.1",
		"  took temporary buffer 4.1, 16 bytes at 0",
		"  took temporary mesh 1.1",
		"  versioned material 1.1",
		"",
		"  made pipeline of " + litDescription,
		"  made pipeline of shader 3.1, compute cull",
		"  made bind group of parameters ×2",
		"  made bind group of a material's parameters",
		"  made bind group of defaults",
		"",
		"  ! render: a copy refused",
		"",
		"  pass timings",
		`    list order 5, pass "main": 3µs`,
		`    render's own list, pass "render: mips": 1µs`,
		"",
	}, "\n")

	if got := inspection.String(); got != want {
		gotLines := strings.Split(got, "\n")
		wantLines := strings.Split(want, "\n")
		for index := range max(len(gotLines), len(wantLines)) {
			var gotLine, wantLine string
			if index < len(gotLines) {
				gotLine = gotLines[index]
			}
			if index < len(wantLines) {
				wantLine = wantLines[index]
			}
			if gotLine != wantLine {
				t.Errorf("String's line %d is\n%q\nwant\n%q", index+1, gotLine, wantLine)
			}
		}
		t.Logf("String wrote\n%s", got)
	}
}

func TestAnInspectionsStringWritesAPassParameterChangeAndTheMaterialUnderItAgainAndEachPassFromNone(t *testing.T) {
	material := InspectedMaterial{VertexEntryPoint: "vertex_main", FragmentEntryPoint: "fragment_main"}
	first := []InspectedParameter{{Name: "camera", Uniform: []byte{1}}}
	second := []InspectedParameter{{Name: "camera", Uniform: []byte{2}}}
	draw := func(passParameters []InspectedParameter) InspectedDraw {
		return InspectedDraw{Material: material, PassParameters: passParameters, VertexCount: 3, InstanceCount: 1}
	}
	pass := InspectedPass{Label: "p", DepthStencil: DepthStencilTarget{Texture: makeTestHandle[Texture](t, "texture", 1)}, Draws: []InspectedDraw{draw(first), draw(second)}}
	inspection := Inspection{CommandLists: []InspectedCommandList{{Label: "l", Passes: []InspectedPass{pass}}, {Label: "m", Passes: []InspectedPass{pass}}}}

	materialLine := "      material of render's own shader, vertex vertex_main, fragment fragment_main · default state"
	passLines := []string{
		`    pass "p" → depth-stencil texture 1.1`,
		"      pass parameter @group(0) @binding(0) camera = uniform 01",
		materialLine,
		"        draw vertex count 3, instance count 1",
		"      pass parameter @group(0) @binding(0) camera = uniform 02",
		materialLine,
		"        draw vertex count 3, instance count 1",
	}
	want := strings.Join(append(append(append([]string{"frame 0, interpolated tick 0", "", `  list 1 "l"`}, passLines...), "", `  list 2 "m"`), append(passLines, "")...), "\n")
	if got := inspection.String(); got != want {
		t.Errorf("String wrote\n%s\nwant\n%s", got, want)
	}
}
