package canvas

import (
	"cmp"
	"fmt"
	"slices"
	"sync/atomic"

	"time"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/metronome"
	"github.com/dvoyni/cog/plugins/render"
)

// drawState is canvas's private state: the command list of each task
// declaring a CommandList, in registration order, whether a frame is open for
// entries, the entries and cameras of the frame last sorted, merged from the
// command lists, with each entry's keys, the inspector, what Assets and the
// drawing job keep of each file they used, a reload of the font files asked
// for, the 2D materials it made, and the stopwatches timing its jobs.
type drawState struct {
	// reporter is where reports go.
	reporter *reporter
	// defaultFilter is the filter of an entry naming none,
	// Config.DefaultFilter's, never FilterDefault.
	defaultFilter Filter
	// recording is set from the job opening a frame for entries until the
	// job sorting them.
	recording atomic.Bool
	// commandLists are the tasks', added at registration, while the kernel
	// is composed, and only read after.
	commandLists []*commandList
	// frameCommandList is the frame's command list, every task's appended
	// to it in their order, its cameras then sorted in the order they draw, the
	// default camera among them for a frame of entries whose cameras all keep
	// it, none set included, replaced by the next frame's when it merges.
	frameCommandList commandList
	// sorter sorts them, and holds the frame's entries in sort order, which
	// the renderer regroups once it has found their batch keys.
	sorter entrySorter
	// defaultCameraIndex is where the default camera lies among the frame's
	// cameras, -1 in a frame without it, and takenLayerRanges the layer ranges
	// the others take from a camera that names none, the default one among
	// them, found as it draws.
	defaultCameraIndex int
	takenLayerRanges   []LayerRange
	// inspector keeps the inspection Assets.RequestInspection asks for,
	// shared with reporter and the FontLibrary, which note what goes into
	// it.
	inspector *inspector
	// fileTable keeps what canvas used of each image file and mesh file
	// until it is unloaded: its stamp, which Assets.ReloadChanged compares,
	// its header's size Assets.ImageSize read, Assets.Preload's preloads and
	// the reports raised for it, and it queues Assets.Unload's paths for the
	// renderer and the files and frames Assets.Preload decodes and converts
	// ahead for canvas's decode and conversion jobs. fontReloadRequested is set by Assets.ReloadChanged until
	// the drawing job hands the font files' reload to a task under
	// FontLibrary's write lock.
	fileTable           fileTable
	fontReloadRequested atomic.Bool
	// materials are the 2D materials Assets made.
	materials materialTable
	// frameInspected is set when the frame merged is written down for a
	// pending request, and then commandListEnds holds, for each command list,
	// the index in entries after its last entry.
	frameInspected  bool
	commandListEnds []int
	// sortStopwatch and drawStopwatch time the jobs sorting and drawing a
	// frame inspected, and sortTime is how long it took to sort.
	sortStopwatch metronome.Stopwatch
	drawStopwatch metronome.Stopwatch
	sortTime      time.Duration
}

// addCommandList adds a command list after every one added before it, and
// answers it.
func (s *drawState) addCommandList() *commandList {
	index := len(s.commandLists)
	added := &commandList{
		index: index,
		outsideFrame: Report{
			Kind: ReportKindRecordedOutsideFrame,
			Err:  fmt.Errorf("canvas: command list %d recorded an entry or set a camera while no frame is recording", index),
		},
		slicesDiffer: Report{
			Kind: ReportKindSliceLengthsDiffer,
			Err:  fmt.Errorf("canvas: command list %d was given parallel slices of different lengths, of entries and their arguments, and recorded none of them", index),
		},
		boundsMissing: Report{
			Kind: ReportKindBoundsMissing,
			Err:  fmt.Errorf("canvas: command list %d was given triangles of zero bounds, and recorded none of them: a mesh needs its bounds given, or it would vanish as its origin left a view", index),
		},
	}
	s.commandLists = append(s.commandLists, added)
	return added
}

// closeAndSort closes the frame to entries, replaces the entries and the
// cameras of the frame merged before with each command list's, list after
// list, emptying them, and sorts both: the entries by sort key, to be
// regrouped by batch where their layer asks, and the
// cameras in the order they draw. When the frame recorded entries and set no
// camera without KeepDefaultCamera, the default camera is then put before the
// first camera it does not draw after, to draw the layers none of them take.
// The frame is inspected when a request is pending as it merges, and then
// where each command list's entries end is kept.
func (s *drawState) closeAndSort() {
	s.recording.Store(false)
	s.frameInspected = s.inspector.requestPending.Load()
	if s.frameInspected {
		s.sortStopwatch.Start()
	}
	s.frameCommandList.reset()
	s.commandListEnds = s.commandListEnds[:0]
	for _, taskCommandList := range s.commandLists {
		taskCommandList.appendTo(&s.frameCommandList)
		if s.frameInspected {
			s.commandListEnds = append(s.commandListEnds, len(s.frameCommandList.entries))
		}
	}
	slices.SortStableFunc(s.frameCommandList.cameras, compareCameras)
	s.defaultCameraIndex = -1
	if len(s.frameCommandList.entries) > 0 && !slices.ContainsFunc(s.frameCommandList.cameras, func(camera Camera) bool { return !camera.KeepDefaultCamera }) {
		s.defaultCameraIndex, _ = slices.BinarySearchFunc(s.frameCommandList.cameras, defaultCamera, compareCameras)
		s.frameCommandList.cameras = slices.Insert(s.frameCommandList.cameras, s.defaultCameraIndex, defaultCamera)
	}
	s.findSortKeys()
	s.sorter.sortByKey()
	if s.frameInspected {
		s.sortTime = s.sortStopwatch.Elapsed()
	}
}

// appendLayerRuns appends to runs the runs of the sorted entries that the
// camera at cameraIndex among the frame's draws the layers of, and answers
// runs: those of the layers it names, or, for one that names none, of those
// the others do not take from it, the claiming ones alone, or, from the
// default camera, all of them. A run may be empty.
func (s *drawState) appendLayerRuns(runs [][]sortedEntry, cameraIndex int) [][]sortedEntry {
	cameras := s.frameCommandList.cameras
	entries := s.sorter.entries
	camera := &cameras[cameraIndex]
	if camera.namesLayers() {
		namedRuns := camera.findNamedLayerRuns(entries)
		return append(runs, namedRuns[:]...)
	}
	isDefault := cameraIndex == s.defaultCameraIndex
	s.takenLayerRanges = s.takenLayerRanges[:0]
	for index := range cameras {
		other := &cameras[index]
		if index == cameraIndex || !isDefault && !other.ClaimLayers {
			continue
		}
		if other.takesEveryLayerFrom(camera) {
			return runs
		}
		s.takenLayerRanges = other.appendLayerRanges(s.takenLayerRanges)
	}
	slices.SortFunc(s.takenLayerRanges, func(a, b LayerRange) int { return cmp.Compare(a.From, b.From) })
	// The camera's runs lie between those taken, and past the last,
	// math.MaxInt32's among them, which no half-open range takes.
	untakenStart := 0
	for _, layerRange := range s.takenLayerRanges {
		takenStart := findLayerStart(entries, layerRange.From)
		if takenStart > untakenStart {
			runs = append(runs, entries[untakenStart:takenStart])
		}
		untakenStart = max(untakenStart, findLayerStart(entries, layerRange.To))
	}
	return append(runs, entries[untakenStart:])
}

// findSortKeys writes over the sorter's entries each entry with its sort
// key, in the order merged, for the sorter to sort.
func (s *drawState) findSortKeys() {
	s.sorter.entries = s.sorter.entries[:0]
	for entry := range uint32(len(s.frameCommandList.entries)) {
		s.sorter.entries = append(s.sorter.entries, sortedEntry{key: s.frameCommandList.sortKey(entry), entryIndex: entry})
	}
}

// makeInspection answers the frame sorted, of beat, in canvas's terms, as
// drawing drew it through inventory: each camera that drew, and each that
// culled every entry of its layers, in the order the cameras draw, with
// the batches it drew and the entries it culled, each entry with its place
// among the command lists. It is called
// only for a frame inspected, whose command lists' ends were kept.
func (s *drawState) makeInspection(beat metronome.Beat, inventory render.Inventory, drawing *renderer) Inspection {
	if !s.frameInspected {
		panic("canvas: making the inspection of a frame not inspected, whose command lists' ends were not kept")
	}
	inspection := Inspection{Beat: beat}
	culledCameras := drawing.culledCameras
	for index := range drawing.cameraDraws {
		for len(culledCameras) > 0 && culledCameras[0].drawingBefore == index {
			inspection.Cameras = append(inspection.Cameras, s.makeInspectedCamera(inventory, drawing, &culledCameras[0].draw))
			culledCameras = culledCameras[1:]
		}
		inspection.Cameras = append(inspection.Cameras, s.makeInspectedCamera(inventory, drawing, &drawing.cameraDraws[index]))
	}
	for index := range culledCameras {
		inspection.Cameras = append(inspection.Cameras, s.makeInspectedCamera(inventory, drawing, &culledCameras[index].draw))
	}
	return inspection
}

// makeInspectedCamera answers drawnCamera, of the frame drawing drew
// through inventory, as inspected: its batches, each with its material's
// label and its texture's, and the entries of its layers it culled, those
// not among the entries it draws.
func (s *drawState) makeInspectedCamera(inventory render.Inventory, drawing *renderer, drawnCamera *cameraDraw) InspectedCamera {
	targetDescriptor, _ := inventory.TextureDescriptor(drawnCamera.plan.target.texture)
	inspected := InspectedCamera{
		Camera:       drawnCamera.camera,
		Window:       drawnCamera.plan.target.window,
		TextureLabel: targetDescriptor.Label,
		TargetSize:   m.Vec2i{X: drawnCamera.plan.target.width, Y: drawnCamera.plan.target.height},
		Viewport:     drawnCamera.plan.view.viewport,
		Scale:        drawnCamera.plan.view.scale,
		VisibleRect:  drawnCamera.plan.view.VisibleRect(),
	}
	for _, drawnBatch := range drawnCamera.batches {
		inspectedEntries := make([]InspectedEntry, 0, len(drawnBatch.entries))
		for _, entry := range drawnBatch.entries {
			inspectedEntries = append(inspectedEntries, s.makeInspectedEntry(entry.entryIndex))
		}
		key := drawnBatch.key
		slot, _ := drawing.materials.find(key.material)
		descriptor, _ := inventory.TextureDescriptor(key.texture.Texture)
		inspected.Batches = append(inspected.Batches, InspectedBatch{
			Material:      key.material,
			MaterialLabel: slot.label,
			Texture:       key.texture.Texture,
			TextureLabel:  descriptor.Label,
			Filter:        key.filter,
			Clip:          key.clip,
			InstanceCount: drawnBatch.instanceCount,
			Entries:       inspectedEntries,
		})
	}
	// The entries the camera draws are those of its layer runs it does not
	// cull, in the same order.
	drawnEntries := drawnCamera.entries
	for _, layerRun := range drawnCamera.layerRuns {
		for _, entry := range layerRun {
			if len(drawnEntries) > 0 && drawnEntries[0].entryIndex == entry.entryIndex {
				drawnEntries = drawnEntries[1:]
				continue
			}
			inspected.Culled = append(inspected.Culled, s.makeInspectedEntry(entry.entryIndex))
		}
	}
	return inspected
}

// makeInspectedEntry answers the entry at entryIndex of the frame's as
// inspected: as the frame's command list inspects it, and its place among
// the command lists.
func (s *drawState) makeInspectedEntry(entryIndex uint32) InspectedEntry {
	// The command list holding the entry is the first to end after it.
	commandListIndex, _ := slices.BinarySearch(s.commandListEnds, int(entryIndex)+1)
	commandListStart := 0
	if commandListIndex > 0 {
		commandListStart = s.commandListEnds[commandListIndex-1]
	}
	inspected := s.frameCommandList.inspect(entryIndex)
	inspected.CommandListIndex = commandListIndex
	inspected.IndexInCommandList = int(entryIndex) - commandListStart
	return inspected
}
