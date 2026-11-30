package ui

import (
	"slices"

	engine "github.com/dvoyni/cog/libs/ui"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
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
	// laidOut is what a layout makes, which isLaidOut says waits to be exchanged with
	// what is drawn.
	laidOut   drawingState[ID]
	isLaidOut bool
	// scrollPositions are what a layout makes of where the scroll areas are, which
	// Interactions keeps as laidOut is exchanged with what is drawn, and foundReports what
	// it finds wrong with one tree.
	scrollPositions engine.ScrollPositions[ID]
	foundReports    []error
	reporter        reporter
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
// measured with measurer, scrolled from where state has it, and in the visual states of its
// input, and leaves them in laidOut for exchange, as laid out in the update of beat update.
// Until then what declares between updates, to measure, does so in the same trees, so their
// declaration has not ended.
func (s *declaringState[ID]) layOut(update metronome.Beat, state *interfaceState[ID], manager *platform.WindowManager, inventory render.Inventory, measurer Measurer) {
	s.isDeclaring = false
	s.isLaidOut = false
	s.laidOut.update = update
	s.laidOut.cameras = append(s.laidOut.cameras[:0], drawnCamera{camera: defaultCamera, view: findScreenView(defaultCamera, manager, inventory)})
	state.ReadScrollPositions(&s.scrollPositions)
	for _, declarer := range s.declarers {
		declarer.elements.SetScrollPositions(&s.scrollPositions)
	}
	for index, declarer := range s.declarers {
		if index == len(s.laidOut.trees) {
			s.laidOut.trees = append(s.laidOut.trees, drawnTree[ID]{})
		}
		tree := &s.laidOut.trees[index]
		tree.elements = declarer.elements
		tree.cameraIndex = s.findCamera(declarer, manager, inventory)
		view := s.laidOut.cameras[tree.cameraIndex].view
		declarer.setPixels(view)
		tree.elements.LayOut(view.screen, measurer)
		tree.layers = tree.elements.AppendVisualLayers(tree.layers[:0])
		s.foundReports = tree.elements.AppendReports(s.foundReports[:0])
		if slices.Contains(s.foundReports, engine.ErrScrollAreaWithoutID) {
			s.reporter.reportOnce(declarer.scrollAreaWithoutID)
		}
	}
	s.laidOut.settleLayers(s.reporter)
	s.laidOut.placeTrees()
	s.laidOut.placed.SettleScrollPositions(&s.scrollPositions)
	state.SettleVisualStates(s.laidOut.placed)
	s.laidOut.findCursorShapes(state, manager)
	s.isLaidOut = true
}

// exchange puts what layOut made in place of what drawing holds, has state keep where the scroll
// areas are, and empties the trees that were drawn for what is declared next. Where the layout
// panicked, what is drawn stays as it was.
func (s *declaringState[ID]) exchange(drawing *drawingState[ID], state *interfaceState[ID]) {
	if !s.isLaidOut {
		return
	}
	s.isLaidOut = false
	state.KeepScrollPositions(&s.scrollPositions)
	earlier := *drawing
	*drawing = s.laidOut
	s.laidOut = earlier
	for index, declarer := range s.declarers {
		declarer.elements.EndDeclaration()
		if index < len(s.laidOut.trees) {
			declarer.elements = s.laidOut.trees[index].elements
		} else {
			// The first layout has none to exchange with.
			declarer.elements = engine.NewTree[ID, Measurer, canvas.CommandList, canvas.Material](s.treeElementCount)
		}
		declarer.reset()
		declarer.setPixels(drawing.cameras[drawing.trees[index].cameraIndex].view)
	}
}

// findCamera answers where the camera of declarer's tree lies among cameras, adding it
// where no tree before was given the same, and reporting it where it is uneven.
func (s *declaringState[ID]) findCamera(declarer *declarer[ID], manager *platform.WindowManager, inventory render.Inventory) int {
	camera, ok := declarer.camera.Get()
	if !ok {
		return defaultCameraIndex
	}
	for index := defaultCameraIndex + 1; index < len(s.laidOut.cameras); index++ {
		if s.laidOut.cameras[index].camera == camera {
			return index
		}
	}
	view := findScreenView(camera, manager, inventory)
	if view.isUneven {
		s.reporter.reportOnce(declarer.unevenCamera)
	}
	s.laidOut.cameras = append(s.laidOut.cameras, drawnCamera{camera: camera, view: view})
	return len(s.laidOut.cameras) - 1
}
