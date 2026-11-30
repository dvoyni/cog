package ui

import (
	"cmp"
	"fmt"
	"math"
	"slices"

	"github.com/dvoyni/cog/libs/m"
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
)

// placedTree is libs/ui's, as ui uses it.
type placedTree[ID comparable] = engine.PlacedTree[ID, platform.Window, Measurer, canvas.CommandList, canvas.Material]

// drawingState is what a layout makes: each task's tree, in registration order, and the
// cameras that show them.
type drawingState[ID comparable] struct {
	trees []drawnTree[ID]
	// placed are the trees as they lie in their windows, in the order they are drawn.
	placed engine.PlacedTrees[ID, platform.Window, Measurer, canvas.CommandList, canvas.Material]
	// cameras are those the trees are seen through: the default one first, and
	// then those they were given, each once, in the order of the trees.
	cameras []drawnCamera
	// cursorShapes are those the elements give the windows, where they give any.
	cursorShapes []foundCursorShape
}

// settleLayers finds the layers the default camera takes and those each tree is drawn
// on, reporting the rest of what it shows.
func (s *drawingState[ID]) settleLayers(reporter reporter) {
	// No half-open range holds the last layer, so no camera takes it by name.
	lowestLayer := int32(math.MaxInt32)
	for index := range s.trees {
		tree := &s.trees[index]
		if tree.cameraIndex == defaultCameraIndex && len(tree.layers) > 0 {
			lowestLayer = min(lowestLayer, tree.layers[0])
		}
	}
	byDefault := &s.cameras[defaultCameraIndex]
	byDefault.camera.Layers = canvas.MakeLayers(canvas.LayerRange{From: lowestLayer, To: math.MaxInt32})
	byDefault.isUnused = lowestLayer == math.MaxInt32
	for index := range s.trees {
		tree := &s.trees[index]
		tree.layers = slices.DeleteFunc(tree.layers, func(layer int32) bool {
			if s.takesLayer(&s.cameras[tree.cameraIndex], layer) {
				return false
			}
			if !slices.Contains(tree.reportedLayers, layer) {
				tree.reportedLayers = append(tree.reportedLayers, layer)
				reporter.reportOnce(Report{Kind: ReportKindLayerNotTaken, Err: fmt.Errorf("ui: tree %d shows elements on layer %d, which its camera does not take, so they are not drawn", index, layer)})
			}
			return true
		})
	}
}

// placeTrees finds how the trees, whose layers are settled, lie in their windows, camera
// by camera in the order they are drawn: by their order, and of one order as they are set.
func (s *drawingState[ID]) placeTrees() {
	s.placed = s.placed[:0]
	for index := range s.trees {
		tree := &s.trees[index]
		view := &s.cameras[tree.cameraIndex].view
		s.placed = append(s.placed, placedTree[ID]{
			Tree:          tree.elements,
			Screen:        tree.cameraIndex,
			Layers:        tree.layers,
			Window:        view.window,
			Area:          view.area,
			PointsToUnits: view.pointsToUnits,
			// A texture's screen is seen in no window, and so is one that shows nothing.
			TakesPointer: view.window != (platform.Window{}),
		})
	}
	slices.SortStableFunc(s.placed, func(lower, upper placedTree[ID]) int {
		return cmp.Or(
			cmp.Compare(s.cameras[lower.Screen].camera.Order, s.cameras[upper.Screen].camera.Order),
			cmp.Compare(lower.Screen, upper.Screen),
		)
	})
}

// findCursorShapes finds the shapes the trees, which are placed, give the cursors of the
// windows of manager, by the pointers and the holds of state.
func (s *drawingState[ID]) findCursorShapes(state *interfaceState[ID], manager *platform.WindowManager) {
	s.cursorShapes = s.cursorShapes[:0]
	var windowBuffer [8]platform.Window
	for _, window := range manager.AppendWindows(windowBuffer[:0]) {
		if shape, ok := state.FindCursorShape(s.placed, window); ok {
			s.cursorShapes = append(s.cursorShapes, foundCursorShape{window: window, shape: platformCursorShapes[shape]})
		}
	}
}

// draw sets the trees' cameras on list, and records into it what each tree shows,
// the trees in their order, the visuals measuring with measurer.
func (s *drawingState[ID]) draw(list canvas.CommandList, measurer Measurer) {
	for index := range s.cameras {
		if drawn := &s.cameras[index]; !drawn.isUnused {
			list.SetCamera(drawn.camera)
		}
	}
	for index := range s.trees {
		tree := &s.trees[index]
		if !s.cameras[tree.cameraIndex].view.isVisible {
			continue
		}
		tree.elements.Draw(measurer, func(element DrawnElement) (canvas.CommandList, bool) {
			if _, isTaken := slices.BinarySearch(tree.layers, element.Layer); !isTaken {
				return canvas.CommandList{}, false
			}
			// An element cut to nothing is not drawn, so no clip is the zero
			// rectangle, which means none.
			return list.Narrowed(canvas.NarrowOptions{Layer: element.Layer, Clip: element.Clip.Or(m.Rect{})}), true
		})
	}
}

// takesLayer answers whether drawn, one of the cameras, takes layer. One that names
// no layers takes those no other claims, as far as the cameras ui sets go: the game's
// others are not known to it.
func (s *drawingState[ID]) takesLayer(drawn *drawnCamera, layer int32) bool {
	if drawn.isUnused {
		return false
	}
	if namesLayers, holdsLayer := drawn.findLayer(layer); namesLayers {
		return holdsLayer
	}
	for index := range s.cameras {
		other := &s.cameras[index]
		if other.isUnused || !other.camera.ClaimLayers {
			continue
		}
		// One that claims every layer takes none from another that does, itself
		// among them.
		otherNamesLayers, otherHoldsLayer := other.findLayer(layer)
		if otherHoldsLayer || !otherNamesLayers && !drawn.camera.ClaimLayers {
			return false
		}
	}
	return true
}

// drawnTree is one tree as it was laid out.
type drawnTree[ID comparable] struct {
	elements *elementTree[ID]
	// cameraIndex is where its camera lies among the cameras.
	cameraIndex int
	// layers are those its visuals are on that its camera takes, the lowest first,
	// and reportedLayers those it did not take, once reported.
	layers         []int32
	reportedLayers []int32
}
