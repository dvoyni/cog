package ui

import (
	"math"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/render"
)

// defaultCameraIndex is where the default camera lies among the cameras.
const defaultCameraIndex = 0

// defaultCameraOrder is above the order of every other camera: the one above it is
// render's own.
const defaultCameraOrder render.Order = math.MaxInt32 - 1

// defaultCamera is the camera of the trees given none, but for its layers, which
// are theirs: one unit to a point from the main window's top left, clearing nothing.
// canvas's default camera still draws the layers it leaves, and a camera that names
// none does not draw its layers again.
var defaultCamera = canvas.Camera{
	Pivot:             m.Vec2{X: -0.5, Y: -0.5},
	Order:             defaultCameraOrder,
	KeepDefaultCamera: true,
	ClaimLayers:       true,
}

// drawnCamera is a camera trees are seen through.
type drawnCamera struct {
	camera canvas.Camera
	// view is the screen it showed as they were laid out.
	view screenView
	// isUnused is whether it is the default one, with no layer to take.
	isUnused bool
}

// isOnTexture is whether the camera draws into a texture.
func (d *drawnCamera) isOnTexture() bool { return d.camera.Texture != (render.Texture{}) }

// findLayer answers whether the camera names any layers, and whether layer is among
// them.
func (d *drawnCamera) findLayer(layer int32) (namesLayers, holdsLayer bool) {
	for _, layerRange := range d.camera.Layers {
		namesLayers = namesLayers || layerRange.From < layerRange.To
		holdsLayer = holdsLayer || layerRange.From <= layer && layer < layerRange.To
	}
	return namesLayers, holdsLayer
}
