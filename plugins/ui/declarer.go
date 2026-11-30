package ui

import (
	"fmt"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
)

// elementTree is the library's tree as ui uses it.
type elementTree[ID comparable] = engine.Tree[ID, Measurer, canvas.CommandList, canvas.Material]

// declarer is what one task's Tree declares into.
type declarer[ID comparable] struct {
	// elements is the tree being declared, which is exchanged with the one drawn
	// once it is laid out.
	elements *elementTree[ID]
	// camera is the one SetCamera gave this update, absent for the default one.
	camera m.Maybe[canvas.Camera]
	// floatingPointPosition is Config's.
	floatingPointPosition bool
	// outsideEvent is its report of what it declares outside DeclareEvent, and
	// unevenCamera of a camera that keeps no whole pixels, each made once so that a
	// mistake made each update allocates nothing.
	outsideEvent error
	unevenCamera error
	// scrollAreaWithoutID is its report of what scrolls with no ID, made once as they are.
	scrollAreaWithoutID error
}

// newDeclarer answers the declarer of the tree numbered number, in registration order,
// with room for elementCount elements.
func newDeclarer[ID comparable](number, elementCount int, floatingPointPosition bool) *declarer[ID] {
	return &declarer[ID]{
		elements:              engine.NewTree[ID, Measurer, canvas.CommandList, canvas.Material](elementCount),
		floatingPointPosition: floatingPointPosition,
		outsideEvent: Report{
			Kind: ReportKindDeclaredOutsideEvent,
			Err:  fmt.Errorf("ui: tree %d was given a root or a camera, or told to scroll, outside DeclareEvent: not by a job scheduled after its Ready and joined to it", number),
		},
		unevenCamera: Report{
			Kind: ReportKindCameraUneven,
			Err:  fmt.Errorf("ui: the camera of tree %d is turned, mirrored or shows different pixels to a unit on X and Y, so what it shows is laid out at the X scale in floating point", number),
		},
		scrollAreaWithoutID: Report{
			Kind: ReportKindScrollAreaWithoutID,
			Err:  fmt.Errorf("ui: tree %d: %w", number, engine.ErrScrollAreaWithoutID),
		},
	}
}

// reset empties what it declares into, with no camera of its own.
func (d *declarer[ID]) reset() {
	d.elements.Reset()
	d.camera = m.Maybe[canvas.Camera]{}
}

// setPixels has the elements measured and laid out by the pixels of view, whole ones
// unless Config turns them off or view cannot keep them.
func (d *declarer[ID]) setPixels(view screenView) {
	d.elements.SetPixelsPerUnit(view.pixelsPerUnit)
	d.elements.SetFloatingPointPosition(d.floatingPointPosition || view.isUneven)
}
