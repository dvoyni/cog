package ui_test

import (
	"testing"

	"github.com/dvoyni/cog/kernel"
	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/ui"
)

// materialVisual is a game's own visual that notes the materials it is told, in what its
// params point to.
type materialVisual struct{}

func (materialVisual) DefaultSize(ui.Measurer, *[2]canvas.Material) m.Vec2 {
	return m.Vec2{X: 10, Y: 10}
}

func (materialVisual) Draw(_ canvas.CommandList, element ui.DrawnElement, told *[2]canvas.Material) {
	*told = [2]canvas.Material{element.Material, element.TextMaterial}
}

func TestAMaterialOnARootReachesEveryVisualInsideIt(t *testing.T) {
	var near, deep, freed, outside [2]canvas.Material
	h := newHarness(t)
	h.Declare(func(tree tree) {
		tree.Add(0,
			tree.Overlay(
				tree.Visual(materialVisual{}, &near),
				tree.Vertical(tree.Horizontal(tree.Visual(materialVisual{}, &deep))),
				tree.Visual(materialVisual{}, &freed).Material(canvas.Material{}),
			).Material(canvas.SDFMaterial).TextMaterial(canvas.TextMaterial),
			tree.Visual(materialVisual{}, &outside),
		)
	})

	h.Step()

	both := [2]canvas.Material{canvas.SDFMaterial, canvas.TextMaterial}
	if near != both || deep != both {
		t.Errorf("inside the root, %v and %v were told, want %v", near, deep, both)
	}
	if want := ([2]canvas.Material{{}, canvas.TextMaterial}); freed != want {
		t.Errorf("an element freed of the material was told %v, want %v", freed, want)
	}
	if outside != ([2]canvas.Material{}) {
		t.Errorf("outside the root, %v was told, want canvas's defaults", outside)
	}
}

func TestEveryBuiltInPictureAndFillIsDrawnWithTheMaterial(t *testing.T) {
	for name, declare := range map[string]func(tree tree) element{
		"image":            func(tree tree) element { return tree.Image(ui.SpriteParams{Image: wideImage}) },
		"nine-slice":       func(tree tree) element { return tree.Image9Sliced(ui.Sprite9SlicedParams{Image: panelImage}) },
		"tiled nine-slice": func(tree tree) element { return tree.Image9SliceTiled(ui.Sprite9SliceTiledParams{Images: frameImages}) },
		"colour panel":     func(tree tree) element { return tree.ColorPanel(ui.ColorParams{}) },
	} {
		t.Run(name, func(t *testing.T) {
			h := newPictureHarness(t)
			h.Declare(func(tree tree) {
				tree.Add(0, tree.Overlay(declare(tree).Width(40).Height(40)).Material(canvas.SDFMaterial))
			})

			h.Step()

			batches := lastFrame(t, h).Cameras[1].Batches
			if len(batches) == 0 {
				t.Error("nothing was drawn")
			}
			for _, batch := range batches {
				if batch.Material != canvas.SDFMaterial {
					t.Errorf("drawn with %v, want %v", batch.MaterialLabel, canvas.SDFMaterial)
				}
			}
		})
	}
}

// otherArgument is a material argument laid out as canvas's Profile is, and another type.
type otherArgument canvas.Profile

// makeMaterialPlugin answers a plugin that makes a text material taking argument, through
// canvas's own shader of text, as it first reacts, and puts it in made.
func makeMaterialPlugin(argument canvas.ArgumentType, made *canvas.Material) kernel.Plugin {
	return testPlugin{name: "material maker", init: func(configurator *kernel.Configurator) {
		joinReacting(configurator, configurator.RegisterTask1(func(_ *kernel.Kernel, _ kernel.NoArg, assets canvas.Assets) kernel.NoResult {
			if *made == (canvas.Material{}) {
				*made = assets.MakeMaterial(canvas.MaterialDescriptor{
					Label:            "test text",
					Shader:           "cog.canvas/text.wgsl",
					VertexEntryPoint: "canvas_text_vertex",
					Argument:         argument,
				})
			}
			return kernel.NoResult{}
		}), kernel.NoArg{})
	}}
}

func TestALabelIsDrawnWithItsTextMaterialWhichIsGivenItsProfile(t *testing.T) {
	for _, test := range []struct {
		name      string
		argument  canvas.ArgumentType
		isRefused bool
	}{
		{"one that takes a profile", canvas.ArgumentOf[canvas.Profile](), false},
		{"one that takes another argument", canvas.ArgumentOf[otherArgument](), true},
	} {
		t.Run(test.name, func(t *testing.T) {
			var textMaterial canvas.Material
			h := newHarness(t,
				makeMaterialPlugin(test.argument, &textMaterial),
				makeDeclaringPlugin(func(tree tree) {
					tree.Add(0, tree.Overlay(tree.Label(ui.TextParams{Text: "label"})).Material(canvas.SDFMaterial).TextMaterial(textMaterial))
				}),
			)
			if test.isRefused {
				h.Harness.ExpectReport(canvas.ReportKindArgumentRefused)
			}

			h.Step()

			if reports := h.Harness.Reports(); (len(reports) == 1) != test.isRefused {
				t.Errorf("canvas reported %v, want a refusal: %v", reports, test.isRefused)
			}
			if test.isRefused {
				return
			}
			batches := lastFrame(t, h).Cameras[1].Batches
			if len(batches) != 1 || batches[0].Material != textMaterial || batches[0].MaterialLabel != "test text" {
				t.Errorf("drew %+v, want the label with its text material", batches)
			}
		})
	}
}
