package ui_test

import (
	"testing"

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
