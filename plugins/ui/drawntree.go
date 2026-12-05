package ui

import (
	"slices"

	"github.com/dvoyni/cog/libs/m"
	"github.com/dvoyni/cog/plugins/canvas"
	"github.com/dvoyni/cog/plugins/metronome"
)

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

// draw draws the tree into list, the visuals measuring with measurer.
func (t *drawnTree[ID]) draw(list canvas.CommandList, measurer Measurer) {
	t.elements.Draw(measurer, func(element DrawnElement) (canvas.CommandList, bool) {
		return t.place(list, element.Layer, element.Clip)
	})
}

// drawInspected draws as draw does, and names in inspected, the tree written down, the
// entries each element records.
func (t *drawnTree[ID]) drawInspected(list canvas.CommandList, measurer Measurer, inspected *InspectedTree[ID]) {
	elementsInDrawOrder := make([]*InspectedElement[ID], len(inspected.Elements))
	for index := range inspected.Elements {
		if element := &inspected.Elements[index]; element.Active {
			elementsInDrawOrder[element.DrawOrder] = element
		}
	}
	// Each element is placed right before its visual records, so the entries up to
	// where the next one is placed are its own.
	var recording *InspectedElement[ID]
	endRecording := func() {
		if recording != nil {
			_, recording.Entries.To = list.NextEntry()
		}
	}
	t.elements.Draw(measurer, func(element DrawnElement) (canvas.CommandList, bool) {
		endRecording()
		placed, isPlaced := t.place(list, element.Layer, element.Clip)
		if isPlaced {
			recording = elementsInDrawOrder[element.DrawOrder]
			recording.Entries.CommandListIndex, recording.Entries.From = list.NextEntry()
		}
		return placed, isPlaced
	})
	endRecording()
}

// inspect answers the tree written down, as update laid it out and drawn shows it, with
// no canvas entries yet.
func (t *drawnTree[ID]) inspect(drawn *drawnCamera, update metronome.Beat) InspectedTree[ID] {
	laidOut := t.elements.Inspect(nil)
	inspected := InspectedTree[ID]{
		Camera:                drawn.camera,
		IsVisible:             drawn.view.isVisible && !drawn.isUnused,
		Window:                drawn.view.window,
		Update:                update,
		Screen:                laidOut.Screen,
		SafeArea:              laidOut.SafeArea,
		PixelsPerUnit:         laidOut.PixelsPerUnit,
		FloatingPointPosition: laidOut.FloatingPointPosition,
		Elements:              make([]InspectedElement[ID], len(laidOut.Elements)),
	}
	for index := range laidOut.Elements {
		element := &laidOut.Elements[index]
		inspected.Elements[index].InspectedElement = *element
		if element.Active {
			inspected.Elements[index].WindowRect = drawn.view.findWindowRect(element.Box)
		}
	}
	return inspected
}

// place answers what an element on layer, cut to clip, is drawn into, of list, and false
// where the tree's camera does not take the layer.
func (t *drawnTree[ID]) place(list canvas.CommandList, layer int32, clip m.Maybe[m.Rect]) (canvas.CommandList, bool) {
	if _, isTaken := slices.BinarySearch(t.layers, layer); !isTaken {
		return canvas.CommandList{}, false
	}
	// An element cut to nothing is not drawn, so no clip is the zero
	// rectangle, which means none.
	return list.Narrowed(canvas.NarrowOptions{Layer: layer, Clip: clip.Or(m.Rect{})}), true
}
