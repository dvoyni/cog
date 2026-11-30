package ui

import (
	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/platform"
	"github.com/dvoyni/cog/plugins/render"
)

// declaringState is ui's private state of what is being declared: the tree of each
// task that takes one, in registration order. Such a task holds its read lock, and
// what opens the trees and lays them out its write lock, so neither overlaps a job
// that declares.
type declaringState[ID comparable] struct {
	// declarers are added at registration, while the kernel is composed.
	declarers []*declarer[ID]
	// isDeclaring is set from the job opening the trees until the one laying them
	// out.
	isDeclaring bool
	// cameras are those a layout finds, until it exchanges them with the ones
	// drawn through.
	cameras  []drawnCamera
	reporter reporter
	// treeElementCount and floatingPointPosition are Config's.
	treeElementCount      int
	floatingPointPosition bool
}

// addDeclarer adds a declarer after every one added before it, and answers it.
func (s *declaringState[ID]) addDeclarer() *declarer[ID] {
	added := newDeclarer[ID](len(s.declarers), s.treeElementCount, s.floatingPointPosition)
	s.declarers = append(s.declarers, added)
	return added
}

// open empties the trees and opens them for declaring, each without a camera of its
// own and with the pixels of the default one's main window, for Measure to go by. A
// layout that panicked left them as they were declared.
func (s *declaringState[ID]) open(manager *platform.WindowManager) {
	s.isDeclaring = true
	// The default camera shows no texture, so nothing is asked of an inventory.
	view := findScreenView(defaultCamera, manager, render.Inventory{})
	for _, declarer := range s.declarers {
		declarer.reset()
		declarer.setPixels(view)
	}
}

// layOut closes the trees to declaring, lays each out on the screen its camera shows,
// measured with measurer, and then exchanges them all, and their cameras, with those in drawing, emptied for
// what is declared next. Where a layout panics, what is drawn stays as it was.
func (s *declaringState[ID]) layOut(drawing *drawingState[ID], manager *platform.WindowManager, inventory render.Inventory, measurer Measurer) {
	s.isDeclaring = false
	s.cameras = append(s.cameras[:0], drawnCamera{camera: defaultCamera, view: findScreenView(defaultCamera, manager, inventory)})
	for _, declarer := range s.declarers {
		declarer.cameraIndex = s.findCamera(declarer, manager, inventory)
		view := s.cameras[declarer.cameraIndex].view
		declarer.setPixels(view)
		declarer.elements.LayOut(view.screen, measurer)
	}
	for index, declarer := range s.declarers {
		if index == len(drawing.trees) {
			// The first layout has none to exchange with yet.
			elements := engine.NewTree[ID, Measurer, canvas.CommandList, canvas.Material](s.treeElementCount)
			drawing.trees = append(drawing.trees, drawnTree[ID]{elements: elements})
		}
		drawn := &drawing.trees[index]
		laidOut := declarer.elements
		laidOut.EndDeclaration()
		declarer.elements = drawn.elements
		drawn.elements = laidOut
		drawn.cameraIndex = declarer.cameraIndex
		drawn.layers = laidOut.AppendVisualLayers(drawn.layers[:0])
		declarer.reset()
		declarer.setPixels(s.cameras[declarer.cameraIndex].view)
	}
	earlierCameras := drawing.cameras
	drawing.cameras = s.cameras
	s.cameras = earlierCameras
}

// findCamera answers where the camera of declarer's tree lies among cameras, adding it
// where no tree before was given the same, and reporting it where it is uneven.
func (s *declaringState[ID]) findCamera(declarer *declarer[ID], manager *platform.WindowManager, inventory render.Inventory) int {
	camera, ok := declarer.camera.Get()
	if !ok {
		return defaultCameraIndex
	}
	for index := defaultCameraIndex + 1; index < len(s.cameras); index++ {
		if s.cameras[index].camera == camera {
			return index
		}
	}
	view := findScreenView(camera, manager, inventory)
	if view.isUneven {
		s.reporter.reportOnce(declarer.unevenCamera)
	}
	s.cameras = append(s.cameras, drawnCamera{camera: camera, view: view})
	return len(s.cameras) - 1
}
