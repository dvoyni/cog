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
	// focusRequests are what Focus and ClearFocus asked this update, in their order: the ID
	// of what takes focus, absent where it is cleared.
	focusRequests []m.Maybe[ID]
	// floatingPointPosition is Config's.
	floatingPointPosition bool
	// outsideEvent is its report of what it declares outside DeclareEvent, unevenCamera
	// of a camera that keeps no whole pixels, focusOnTexture of focus asked for in it
	// while it is drawn into a texture, and scrollAreaWithoutID and focusKeeperWithoutID of
	// what scrolls and what is to keep focus inside it with no ID, each made once so that a
	// mistake made each update allocates nothing.
	outsideEvent         error
	unevenCamera         error
	focusOnTexture       error
	scrollAreaWithoutID  error
	focusKeeperWithoutID error
}

// newDeclarer answers the declarer of the tree numbered number, in registration order,
// with room for elementCount elements.
func newDeclarer[ID comparable](number, elementCount int, floatingPointPosition bool) *declarer[ID] {
	return &declarer[ID]{
		elements:              engine.NewTree[ID, Measurer, canvas.CommandList, canvas.Material](elementCount),
		floatingPointPosition: floatingPointPosition,
		outsideEvent: Report{
			Kind: ReportKindDeclaredOutsideEvent,
			Err:  fmt.Errorf("ui: tree %d was given a root or a camera, asked of focus or a text field, or told to scroll, outside DeclareEvent: not by a job scheduled after its Ready and joined to it", number),
		},
		unevenCamera: Report{
			Kind: ReportKindCameraUneven,
			Err:  fmt.Errorf("ui: the camera of tree %d is turned, mirrored or shows different pixels to a unit on X and Y, so what it shows is laid out at the X scale in floating point", number),
		},
		scrollAreaWithoutID: Report{
			Kind: ReportKindScrollAreaWithoutID,
			Err:  fmt.Errorf("ui: tree %d: %w", number, engine.ErrScrollAreaWithoutID),
		},
		focusKeeperWithoutID: Report{
			Kind: ReportKindFocusKeeperWithoutID,
			Err:  fmt.Errorf("ui: tree %d: %w", number, engine.ErrFocusKeeperWithoutID),
		},
		focusOnTexture: Report{
			Kind: ReportKindFocusOnTexture,
			Err:  fmt.Errorf("ui: focus was asked for or cleared in tree %d, which is drawn into a texture, and takes none", number),
		},
	}
}

// reset empties what it declares into, with no camera of its own and nothing asked of
// focus.
func (d *declarer[ID]) reset() {
	d.elements.Reset()
	d.camera = m.Maybe[canvas.Camera]{}
	clear(d.focusRequests)
	d.focusRequests = d.focusRequests[:0]
}

// setPixels has the elements measured and laid out by the pixels of view, whole ones
// unless Config turns them off or view cannot keep them.
func (d *declarer[ID]) setPixels(view screenView) {
	d.elements.SetPixelsPerUnit(view.pixelsPerUnit)
	d.elements.SetFloatingPointPosition(d.floatingPointPosition || view.isUneven)
}
