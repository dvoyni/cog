package plugin

import (
	"embed"
	"io/fs"

	"github.com/dvoyni/cog/plugins/canvas"
)

// embeddedShaders are the shaders of the demo's 2D materials, in its assets folder, each
// with its binding declaration beside it, which render's cmd/declarebindings generates.
//
//go:generate go run github.com/dvoyni/cog/plugins/render/cmd/declarebindings -directory assets -mount cog.canvas=../../../../canvas/assets shaders/grey.wgsl
//go:embed assets
var embeddedShaders embed.FS

// makeShaderFS answers the embedded shaders, under the paths the demo names them by.
func makeShaderFS() (fs.FS, error) { return fs.Sub(embeddedShaders, "assets") }

// demoMaterials are the demo's own 2D materials, made by the first job that declares. They
// are a private resource.
type demoMaterials struct {
	// grey paints in shades of grey.
	grey canvas.Material
}

// makeOnce makes the materials the first time it is called.
func (d *demoMaterials) makeOnce(assets canvas.Assets) {
	if d.grey == (canvas.Material{}) {
		d.grey = assets.MakeMaterial(canvas.MaterialDescriptor{Label: "grey", Shader: "shaders/grey.wgsl"})
	}
}
